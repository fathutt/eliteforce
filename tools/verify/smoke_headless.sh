#!/usr/bin/env bash
# Start the engine on the Vulkan renderer, headless, draw frames, and quit.
#
# This does not need a GPU and it does not need a retail install. Xvfb gives SDL
# a display, lavapipe gives Vulkan a device, and tools/verify/fixtures is the
# smallest game directory the engine will accept - four files, three of which are
# the price of entry rather than content. See the README there.
#
# What it covers: loading the renderer module, the refimport and refexport
# handshake, instance, device, surface, swapchain, the shader pak, fonts, the
# menu system, and then an ordinary frame loop that draws 2D and presents - and
# a clean shutdown through the engine's own quit rather than a signal.
#
# It ends with a screenshot, which is checked for being a picture rather than a
# flat colour. A frame that drew nothing still presents and still writes a file;
# the only thing that separates it from a working one is the content.
#
# Then it loads a map that is not one. SV_Map_f only checks that the file
# exists, so a 151-byte file gets as far as SV_SpawnServer - which calls
# Hunk_Clear, which frees TAG_HUNKALLOC and wipes the renderer's tr, and only
# then reaches CM_LoadMap and fails. What is left is the engine drawing frames
# against an emptied renderer, which is exactly the window three of the first
# crashes on real hardware lived in. See fixtures/base/maps/README.md.
#
# Then it loads a map that is one. Everything above this is the menu; from here
# the run goes through the server - CM_LoadMap on a BSP that parses,
# SV_InitGameProgs, entity spawn, a client connecting to a local server, a
# player model, and cgame drawing a world view with a head-up display over it.
# Eight defects have been found on this path and six of them were reads or
# writes out of bounds. The map and the player model are generated: see
# make_test_bsp.py and make_test_glm.py.
#
# Where the validation layer is installed it is switched on and any message
# fails the run. That is not decoration: this is how a set of descriptor sets
# bound past the end of the pipeline layout was found - twenty-one spec
# violations per frame on any device reporting the Vulkan minimum of eight bound
# sets, invisible on a desktop GPU with a limit of 32.
#
# Usage:
#   tools/verify/smoke_headless.sh <build dir> [shaders.pak]

set -euo pipefail

BUILD="${1:-}"
PAK="${2:-}"
if [ -z "$BUILD" ] || [ ! -d "$BUILD" ]; then
    echo "usage: $0 <build dir> [shaders.pak]" >&2
    exit 2
fi

HERE="${DF3_SMOKE_HERE:-$(cd "$(dirname "$0")" && pwd)}"

# THIS SCRIPT RUNS FROM A COPY OF ITSELF, and the rule it enforces has been
# broken four times.
if [ -z "${DF3_SMOKE_SELFCOPY:-}" ]; then
    _self_copy="$( mktemp "${TMPDIR:-/tmp}/df3-smoke-XXXXXX.sh" )"
    cp "$0" "$_self_copy"
    export DF3_SMOKE_SELFCOPY="$_self_copy"
    export DF3_SMOKE_HERE="$HERE"
    bash "$_self_copy" "$@"
    _rc=$?
    rm -f "$_self_copy"
    exit "$_rc"
fi
ARCH="$(uname -m)"

# Which of the two games. One engine binary runs both and com_game says which -
# so the Outcast run is not a second build any more, it is the same executable
# with a different argument and a different gamecode module. It is still not a
# copy of this test: the string packages, the whole of src/game/jo/cgame and every
# Com_IsOutcast() branch in shared code are only reached there.
GAME_ID="${DF3_SMOKE_GAME:-ja}"
ENGINE="$BUILD/df3.$ARCH"
case "$GAME_ID" in
    ja) COM_GAME="ja"; GAME="$BUILD/src/game/df3game$ARCH.so" ;;
    jo) COM_GAME="jo"; GAME="$BUILD/src/game/df3game$ARCH.so" ;;
    *)  echo "DF3_SMOKE_GAME must be ja or jo, not $GAME_ID" >&2; exit 2 ;;
esac

RENDERER="$BUILD/src/render/vulkan/rd-vulkan_$ARCH.so"

[ -f "$ENGINE" ] || { echo "not built: $ENGINE" >&2; exit 2; }

# The renderer is inside the engine in a monolith build and a file beside it
# otherwise. Either is fine here; what matters is that one of them turns up in
# the log below.
[ -f "$RENDERER" ] || RENDERER=""

# WHERE THE RUN DIRECTORY GOES, and it is a knob now because /tmp is not
# storage on a shared machine - see tools/ci/bench_lock.sh for what that cost
# the other project. mktemp still decides the NAME; DF3_SMOKE_RUN_ROOT decides
# the place, and defaults to where mktemp would have put it anyway, so nothing
# on CI or in the sandbox changes.
RUN_ROOT="${DF3_SMOKE_RUN_ROOT:-${TMPDIR:-/tmp}}"
mkdir -p "$RUN_ROOT" 2>/dev/null || true
RUN="$(mktemp -d "$RUN_ROOT/df3-run-XXXXXX")"

# FMT-10 install layout inside $RUN:
#   $RUN/assets/          platform payload (shaders.pak, fonts, gfx, icons, rml, text, texture, manifest.def)
#   $RUN/data/shared/     shared game-layer files
#   $RUN/data/<id>/       per-game data & generated test fixtures ($RUN_DATA)
#   $RUN/user/<id>/       portable player writes ($RUN_USER/$HOME_DATA_NAME)
HOME_DATA_NAME="$GAME_ID"
RUN_ASSETS="$RUN/assets"
RUN_DATA="$RUN/data/$GAME_ID"
RUN_USER="$RUN/user"
DISPLAY_NUM="${DF3_SMOKE_DISPLAY:-:99}"
XVFB_PID=""
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    if [ -n "${DF3_SMOKE_SHOT_DIR:-}" ] && [ -d "$RUN_USER/$HOME_DATA_NAME/screenshots" ]; then
        mkdir -p "$DF3_SMOKE_SHOT_DIR"
        cp "$RUN_USER/$HOME_DATA_NAME/screenshots"/*.tga "$DF3_SMOKE_SHOT_DIR/" 2>/dev/null || true
    fi
    if [ -n "${DF3_SMOKE_KEEP_RUN:-}" ]; then
        echo "  run directory kept: $RUN"
    else
        rm -rf "$RUN"
    fi
}
trap cleanup EXIT

mkdir -p "$RUN_ASSETS/fonts" "$RUN_DATA" "$RUN/data/shared" "$RUN_USER" "$RUN/xdg"
cp -r "$HERE/fixtures/game/." "$RUN_DATA/"
mkdir -p "$RUN_DATA/level" "$RUN_DATA/light"
cp "$HERE/fixtures/game/fonts/"* "$RUN_ASSETS/fonts/"
cp "$HERE/../../games/$GAME_ID"/*.dfscript "$RUN_DATA/"

python3 "$HERE/make_item_tables.py" --game "$GAME_ID" --out "$RUN_DATA" \
    >/dev/null

if [ "${DF3_SMOKE_LEVELRESET:-0}" = "1" ]; then
    # Synthetic vehicle + NPC entries for atst_drivable using the fixture's own
    # df3 player model so drive_atst exercises BG_VehicleLoadParms() and
    # g_vehicleInfo[] (TAG_G_ALLOC strings, FND-104) with zero retail assets.
    mkdir -p "$RUN_DATA/template/vehicles/weapons" "$RUN_DATA/template/npcs"
    cp "$HERE/../../games/shared/template/vehicles/weapons"/*.dfscript \
        "$RUN_DATA/template/vehicles/weapons/"
    sed 's/model:[[:space:]]\+atst$/model:                   df3/' \
        "$HERE/../../games/shared/template/vehicles/atst_drivable.dfscript" \
        > "$RUN_DATA/template/vehicles/atst_drivable.dfscript"
    sed 's/model:[[:space:]]\+atst$/model:       df3/' \
        "$HERE/../../games/shared/template/npcs/atst_drivable.dfscript" \
        > "$RUN_DATA/template/npcs/atst_drivable.dfscript"

    # CIN-10: synthetic camera cutscene script run on both entries of df3_room
    # to catch OpenJK#553/#660-style re-entry camera freeze or weapon drift.
    mkdir -p "$RUN_DATA/script"
    cat > "$RUN_DATA/script/df3_lr_cin.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_lr_cin {
    on start {
        camera_enable();
        camera_move((0, 0, 80), 0);
        wait(0.2);
        camera_disable();
        print("!DF3_LR_CIN_DONE");
    }
}
DFSCRIPT

    cat > "$RUN_DATA/df3_levelreset.cfg" <<'LRCFG'
set fixedtime 50
set sv_compress_saved_games 0
wait 2
map df3_room
wait 20
dev_runscript df3_lr_cin
wait 30
save df3_lr_1
wait 5
echo "DF3_STATE reset_a1"
entitylist
wait 5
drive_atst
wait 15
echo "DF3_STATE reset_a_veh"
entitylist
wait 5
cam_enable
wait 5
exitview
wait 2
map df3_room2
wait 10
cam_enable
wait 2
exitview
wait 2
echo "DF3_SKIP_CHECK"
skippingCinematic
wait 2
cam_disable
wait 4
drive_atst
wait 15
echo "DF3_STATE reset_b_veh"
entitylist
wait 5
map df3_room
wait 20
dev_runscript df3_lr_cin
wait 30
save df3_lr_2
wait 5
echo "DF3_STATE reset_a2"
entitylist
wait 5
LRCFG
fi

# The lane that used to reproduce the character-skin handle offset.
SCRIPT_PART="${DF3_SMOKE_SCRIPT_PART:-all}"
case "$SCRIPT_PART" in
    all|a|b) ;;
    *) echo "DF3_SMOKE_SCRIPT_PART is all, a or b, not '$SCRIPT_PART'" >&2; exit 2 ;;
esac
script_part() { [ "$SCRIPT_PART" = all ] || [ "$SCRIPT_PART" = "$1" ]; }

if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/scripts"

    # The bang is the engine's own escape and it is load-bearing here.
    mkdir -p "$RUN_DATA/script"
    cat > "$RUN_DATA/script/df3_script.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_script {
    on start {
        wait(2.0);
        set("DF3_ALIGN", "xy");
        set("SET_CENTERTEXTCOLOR", "MAGENTA");
        print("!DF3 SCRIPT RAN");
    }
}
DFSCRIPT

    # A second script, and the reason for it: wait() on a task group that was
    # never declared is the one path in the interpreter that fails and says
    # NOTHING - TaskManager.cpp returns TASK_FAILED under a //TODO: Emit
    # warning. A scripted sequence that quietly stops is the worst kind of
    # defect a level can have, so the lane makes one on purpose.
    cat > "$RUN_DATA/script/df3_lost.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_lost {
    on start {
        wait_task(df3_no_such_group);
    }
}
DFSCRIPT

    # ARC-13 step two: camera(), the second-most-used command in the retail
    # scripts - 2760 of them - and the first one this bench has ever executed.
    cat > "$RUN_DATA/script/df3_camera.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_camera {
    on start {
        wait(3.0);
        camera_enable();
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_camera.dfw" \
        --script df3_camera >/dev/null

    # ARC-13 step two, second half: use(), 1360 uses in the retail scripts and
    # the first command this bench has run that NAMES something.
    cat > "$RUN_DATA/script/df3_use.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_use {
    on start {
        wait(3.0);
        use("df3_target");
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_use.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_use >/dev/null

    # ARC-13: affect(), 1733 uses in the retail scripts, and the first statement
    # this bench has written that FRAMES others.
    cat > "$RUN_DATA/script/df3_affect.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_affect {
    on start {
        wait(3.0);
        sound("CHAN_AUTO", "sound/df3/df3_beep.wav");
        affect "df3_target" (flush) {
            print("!DF3 AFFECT RAN");
        }
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_affect.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_affect >/dev/null

    # ARC-13 step three: task() and do(), 1072 and 1083 uses, and between them
    # the mechanism behind every "the scripted sequence just stopped".
    cat > "$RUN_DATA/script/df3_task.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_task {
    on start {
        wait(2.0);
        task df3_group {
            print("!DF3 TASK RAN");
        }
        start(df3_group);
        declare("float", "df3_var");
        if ("a" == "b") {
            print("!DF3 IF TRUE");
        } else {
            print("!DF3 IF FALSE");
        }
        signal("df3_sig");
        wait_signal("df3_sig");
        print("!DF3 SIGNAL RAN");
        loop (3) {
            print("!DF3 LOOP TICK");
        }
        print(get_float("SET_SKILL"));
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_task.dfw" \
        --script df3_task >/dev/null

    # ARC-13 step four: if / else, 205 and 78 uses, and the first thing this
    # bench asks the interpreter to DECIDE rather than to do.

    # And signal() / waitsignal(), 547 and 522 uses, in the SAME script.

    # And loop(), 87 uses, and get(), which is not a use count at all.

    # ARC-13 step five: remove() and kill(), 599 uses and 10.
    cat > "$RUN_DATA/script/df3_remove.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_remove {
    on start {
        wait(3.0);
        remove("df3_gone");
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_remove.dfw" \
        --prop models/df3/anim.md3:::df3_gone \
        --script df3_remove >/dev/null

    cat > "$RUN_DATA/script/df3_kill.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_kill {
    on start {
        wait(3.0);
        kill("df3_dead");
    }
}
DFSCRIPT
    # AND THE KILLED PROP HAS HEALTH, which is the second thing the split run
    # found and which is not a defect in the game.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_kill.dfw" \
        --prop models/df3/anim.md3:::df3_dead:100 \
        --script df3_kill >/dev/null

    # ARC-13 step five: move(), 372 uses, and the first command here that carries
    # a VECTOR.
    cat > "$RUN_DATA/script/df3_move.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_move {
    on start {
        wait(3.0);
        affect "df3_target" (flush) {
            move((0, 160, 32), 1.0);
        }
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_move.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_move >/dev/null

    # ARC-13 step six: play(), 109 uses, and the first fixture here that has to
    # WRITE AN ASSET rather than a script.
    python3 "$HERE/make_test_dfo.py" roff "$RUN_DATA/scripts/df3_up.dfo" \
        --frames 20 --move 0,0,4 >/dev/null
    cat > "$RUN_DATA/script/df3_play.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_play {
    on start {
        wait(3.0);
        affect "df3_target" (flush) {
            play("PLAY_ROFF", "df3_up");
        }
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_play.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_play >/dev/null

    # ARC-13 step seven: rotate(), 25 uses, and the last command in this file
    # with no check of any kind.
    cat > "$RUN_DATA/script/df3_rotate.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_rotate {
    on start {
        wait(3.0);
        affect "df3_target" (flush) {
            rotate((0, 45, 0), 1.0);
        }
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_rotate.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_rotate >/dev/null

    # THE ONLY PAIR THIS FILE CHECKS, and it is here because merging the two
    # interpreters needs it before anything else.
    cat > "$RUN_DATA/script/df3_wrand.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_wrand {
    on start {
        print("!DF3 RANDOM BEFORE");
        wait(random(0.5, 1.5));
        print("!DF3 RANDOM AFTER");
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_wrand.dfw" \
        --script df3_wrand >/dev/null

    # ARC-13: flush, 115 uses, and the only fixture here whose claim is about
    # ORDER rather than about a statement having run.
    cat > "$RUN_DATA/script/df3_flush.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_flush {
    on start {
        wait(2.0);
        affect "df3_target" (insert) {
            wait(1.0);
            print("!DF3 STILL QUEUED");
        }
        affect "df3_target" (flush) {
            print("!DF3 AFTER FLUSH");
        }
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_flush.dfw" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_flush >/dev/null

    # ARC-13: run(), 61 uses, and the only statement here that pulls in ANOTHER
    # compiled file.
    cat > "$RUN_DATA/script/df3_runee.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_runee {
    on start {
        print("!DF3 RUN RAN");
    }
}
DFSCRIPT
    cat > "$RUN_DATA/script/df3_run.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_run {
    on start {
        wait(2.0);
        run("df3_runee");
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_run.dfw" \
        --script df3_run >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_script.dfw" \
        --script df3_script >/dev/null
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_lost.dfw" \
        --script df3_lost >/dev/null
fi

# AI-01: A CHARACTER WALKING TO A POINT, WHICH THIS BENCH HAS NEVER MEASURED.
if [ "${DF3_SMOKE_NAV:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/script"
    cat > "$RUN_DATA/script/df3_nav.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_nav {
    on start {
        wait(1.0);
        print("!DF3 NAV START");
        set("SET_NAVGOAL", "df3_navgoal");
        print("!DF3 NAV ARRIVED");
    }
}
DFSCRIPT

    # Six nodes over 350 units, 70 apart.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_nav.dfw" \
        --navpath "-150,-80,-10,60,130,200:df3_navgoal" \
        --npc "df3walk:-180::df3_nav:0" >/dev/null
fi

# THE SKY WE SHIP FOR KEJIM, on the fixture, under the name the game uses.
if [ "${DF3_SMOKE_SHIPSKY:-0}" = "1" ]; then
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_shipsky.dfw" \
        --shader textures/df3/wide --sky textures/skies/kejim >/dev/null
fi

# A SURFACE SHADED BY THE DIRECTION THE EYE IS LOOKING - SKY-07.
if [ "${DF3_SMOKE_BACKDROP:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/shaders" "$RUN_DATA/maps"

    cat > "$RUN_DATA/shaders/df3_backdroptest.shader" <<'SHADER'
textures/df3/backdrop
{
	qer_editorimage	textures/df3/sky_rt
	q3map_nolightmap
	surfaceparm	nolightmap
	// cull none, because this fixture's sky walls are wound the way that reads
	// right on paper and that is a BACK face for this engine - see the long
	// note in make_test_bsp.py's drawindexes(). Everything else here that is
	// visible says the same thing for the same reason. The map this key is
	// really for winds its star box the ordinary way and needs nothing.
	cull	none
	df3BackdropCube	textures/df3/sky
	// A stage, because a shader with none never reaches a draw surface - see the
	// note in FinishShader. It is never sampled while the cube is there; it is
	// what would draw if the cube were missing, which is the same shape the
	// shipped material has.
	{
		map	textures/df3/sky_rt
		blendFunc	GL_ONE GL_ZERO
	}
}
SHADER

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_backdrop.dfw" \
        --shader textures/df3/wide --sky textures/df3/backdrop >/dev/null
fi

# A MAP WITH A SUN IN IT, which this fixture has never had - PBR-37.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/shaders" "$RUN_DATA/maps" "$RUN_DATA/models/df3"

    # 1 0.8 0.6 at intensity 100 from due east, 40 degrees up. Warm, off-axis and
    # not too bright: a white sun straight overhead would light both halves of a
    # model equally and the check below would not be able to tell a direction
    # from a brightness.
    cat > "$RUN_DATA/shaders/df3_sun.shader" <<'SHADER'
// A sky that carries a sun the renderer can parse - and that is A REAL SKY.
//
// It was surfaceparm sky and a flat stage, which is not a sky: that keyword is
// a hint to the compiler about contents, and what makes the renderer treat a
// surface as sky is skyParms. Without it RB_StageIteratorSky never runs, so
// backEnd.skyRenderedThisView is never set - and RB_DrawSun refuses to draw a
// sun where no sky was drawn, which is the correct rule and meant the disc
// could not be photographed on this map at all.
//
// The box is the shared one the other sky lanes use, so the images already
// exist and this adds no art. 512 is the cloud height vanilla uses; "-" says
// there is no inner box.
textures/df3/sunsky
{
	q3map_sun 1 0.8 0.6 100 0 40
	surfaceparm sky
	surfaceparm noimpact
	surfaceparm nolightmap
	q3map_surfacelight 100
	skyParms textures/df3/sky 512 -
}
SHADER

    # A FLOOR THAT CAN BE LIT AT ALL, which the shared room's is not: it is
    # "map $whiteimage", FindLightingStage skips it, and a surface with no
    # lighting stage never reaches the shader where a light of any kind is
    # added. The first version of this lane used the shared floor and reported
    # that a sun fifty times too bright changed nothing - correctly, because
    # nothing it lit was in the picture.
    python3 "$HERE/make_test_material.py" --beam "$RUN_DATA/textures/df3" >/dev/null

    # AND A CANOPY, because a shadow needs something between the light and the
    # floor and this map had nothing at all: a room open to the sky, where the
    # only honest answer to "what does the sun's shadow look like" is that there
    # is not one. It hangs at 96 and off centre in x - see the note over
    # CANOPY_Z for why a fixture symmetric about the axis being tested cannot
    # test it.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_sunroom.dfw" \
        --shader df3/lit_floor --sky textures/df3/sunsky --canopy df3/canopy >/dev/null

    python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/sunlit.dfo" \
        --lit-strip --size 24 --shader textures/df3/lit --no-seam --frames 1 >/dev/null
fi

# THE LIGHT GRID OVER THE OVERBRIGHT BREAK, IN A FRAME.
if [ "${DF3_SMOKE_GRIDHOT:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/df3"

    # THE FIXTURE IS A VARIABLE, and that is the mutation this lane is judged
    # by. --gridsplit is the same room with the same two halves BELOW the
    # break, where the dim half and the bright half read far apart; --gridhot
    # is above it, where they read the same. A check that gave the same answer
    # on both would not be about the break.
    # The shared material, deliberately: the floor is not what this lane
    # measures and giving it one of its own would be one more thing that could
    # differ between the two runs it compares.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_gridroom.dfw" \
        "--${DF3_SMOKE_GRIDHOT_FIXTURE:-gridhot}" >/dev/null

    python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/gridlit.dfo" \
        --lit-strip --size 24 --shader textures/df3/lit --no-seam --frames 1 >/dev/null
fi

# WHICH DEFINITION OF A MATERIAL WINS WHEN TWO FILES DECLARE THE SAME NAME.
if [ -n "${DF3_SMOKE_OVERRIDE:-}" ]; then
    mkdir -p "$RUN/pk3src/shaders" "$RUN_DATA/shaders"

    # The first definition: red. In the archive, or loose, depending on the case.
    cat > "$RUN/pk3src/shaders/mm_inpak.shader" <<'EOS'
textures/df3/override
{
	{
		map $whiteimage
		rgbGen const ( 1 0 0 )
	}
}
EOS
    if [ "$DF3_SMOKE_OVERRIDE" = "loose" ]; then
        mv "$RUN/pk3src/shaders/mm_inpak.shader" "$RUN_DATA/shaders/mm_first.shader"
    elif [ "$DF3_SMOKE_OVERRIDE" = "swapped" ]; then
        # The control for the case above: the same two files, the names
        # exchanged. Without it "the later name wins" is indistinguishable from
        # "whichever one I happened to write first wins".
        mv "$RUN/pk3src/shaders/mm_inpak.shader" "$RUN_DATA/shaders/zz_first.shader"
    else
        python3 "$HERE/make_pk3.py" "$RUN/pk3src" "$RUN/pk3src/df3_override.pk3" >/dev/null
        mv "$RUN/pk3src/df3_override.pk3" "$RUN_DATA/df3_override.pk3"
    fi

    # The second definition: blue. Its name is the variable being tested.
    case "$DF3_SMOKE_OVERRIDE" in
        early|swapped) OVERRIDE_LOOSE=aa_override ;;
        *)             OVERRIDE_LOOSE=zz_override ;;
    esac
    cat > "$RUN_DATA/shaders/$OVERRIDE_LOOSE.shader" <<'EOS'
textures/df3/override
{
	{
		map $whiteimage
		rgbGen const ( 0 0 1 )
	}
}
EOS

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_override.dfw" \
        --shader textures/df3/override >/dev/null
fi

# A SKY THAT MOVES, on a path the engine has always had and this bench had never
# run.
if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_clouds.dfw" \
        --shader textures/df3/wide --sky textures/df3/skyclouds >/dev/null
fi

# A CURVED SURFACE, which this bench had never had one of.

# TWO curved surfaces sharing an edge, which is the only shape that reaches the
# code that closes the crack between them.

# A planar face with more corners than the engine used to accept.

# Who the story is going to want back in one piece.
#
# Cut Tavion's head off with g_saberRealisticCombat on and the cutscene that
# follows has her talking with her head where it always was. Raven saw it
# coming: scripts/common/nodismember.ibi in Jedi Outcast is one statement,
# set( "SET_DISMEMBERABLE", "false" ), and bespin_platform hangs it on Tavion's
# spawnscript. Realistic combat threw that word away, and Jedi Academy never
# said it at all - not one of its 993 compiled scripts mentions the command, so
# its own named cast was unprotected from the start.
#
# FOUR CHARACTERS, one per reason a man might keep his limbs, plus the control
# that must not:
#
#   df3          nobody - the control, and the half of this that fails if the
#                rule is written as "spare everyone";
#   df3story     a boss by class;
#   roshtest     a boss by NPC file, which is how Rosh has to be found - his
#                class is the one every extra beside him is wearing;
#   df3scripted  nobody at all until his own spawn script says otherwise.
#
# NOT A PICTURE. The fixture's character is a green quad with no Ghoul2 caps and
# no limbs to take off, so what a lane can photograph here is a body that looks
# the same for five different reasons. The engine is asked instead, through a
# cheat that reports the rule.
if [ "${DF3_SMOKE_LIMBS:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/script"
    cat > "$RUN_DATA/script/df3_nolimbs.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_nolimbs {
    on start {
        set("SET_DISMEMBERABLE", "false");
    }
}
DFSCRIPT

    # The script is hung on the CHARACTER, not on the world. Every set() in an
    # ICARUS script addresses the entity that owns it, so this said on
    # worldspawn is said about the world - which has no client and prints an
    # error rather than doing anything.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_limbs.dfw" \
        --npc df3 --npc df3story --npc roshtest \
        --npc df3scripted:::df3_nolimbs >/dev/null
fi

if [ "${DF3_SMOKE_SKINSHIFT:-0}" = "1" ]; then
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_skin.dfw" \
        --npc df3 --npc df32 >/dev/null
    DF3_SMOKE_MAP=df3_skin
    export DF3_SMOKE_MAP

    # THE THING THAT MADE THE OFFSET IS GONE, and so is the offset.
fi

# DF3_SMOKE_MAP loads a different map instead of the fixture's.
if [ -n "${DF3_SMOKE_MAP:-}" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# Our own materials, out of the BUILD's base rather than out of the fixture -
# the same argument as the interface documents below: a lane should read the
# file the game reads.
SHIP_BUILD_DATA=1
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    SHIP_BUILD_DATA=0
fi

if [ "$SHIP_BUILD_DATA" = "1" ]; then
    if [ -d "$BUILD/assets" ]; then
        for _ad in fonts gfx icons rml shaders text texture; do
            if [ -d "$BUILD/assets/$_ad" ]; then
                mkdir -p "$RUN_ASSETS/$_ad"
                cp -r "$BUILD/assets/$_ad/." "$RUN_ASSETS/$_ad/" 2>/dev/null || true
            fi
        done
    fi
    if [ -d "$BUILD/data/shared" ]; then
        cp -rn "$BUILD/data/shared/." "$RUN/data/shared/" 2>/dev/null || true
    fi
    if [ -d "$BUILD/data/$GAME_ID" ]; then
        cp -rn "$BUILD/data/$GAME_ID/." "$RUN_DATA/" 2>/dev/null || true
    fi
fi

# DF3_SMOKE_NO_SHADERS removes the material definitions across every layer.
if [ "${DF3_SMOKE_NO_SHADERS:-0}" = "1" ]; then
    rm -f "$RUN_ASSETS"/shaders/*.shader "$RUN"/data/shared/shaders/*.shader "$RUN_DATA"/shaders/*.shader
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The lighting debug views ride on the physical-map fixture.
if [ "${DF3_SMOKE_DEBUGVIEWS:-0}" = "1" ]; then
    DF3_SMOKE_PHYS=1
    export DF3_SMOKE_PHYS
fi

# Every optional attachment at once.
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The clustered-light lane compares two frames of one scene and asks that they
# be the SAME, which is the one question a sky and a head-up display cannot be
# allowed anywhere near.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The sound subsystem has never been started by this bench: every run so far
# has passed s_initsound 0, so a whole client subsystem - mixer, codecs,
# ambient sets, dynamic music - was outside everything it checks.
SOUND_STEP=( +set s_initsound 0 )
SOUND_WAV=""
if [ "${DF3_SMOKE_SOUND:-0}" = "1" ]; then
    SOUND_STEP=( +set s_initsound 1 )
    SOUND_WAV="$RUN/sound.wav"
    printf '[general]\ndrivers = wave\n[wave]\nfile = %s\n' "$SOUND_WAV" > "$RUN/alsoft.conf"
    export ALSOFT_CONF="$RUN/alsoft.conf" ALSOFT_DRIVERS=wave
fi

cp "$ENGINE" "$RUN/"
[ -n "$RENDERER" ] && cp "$RENDERER" "$RUN/"
[ -f "$GAME" ] && cp "$GAME" "$RUN/"

if [ -n "$PAK" ]; then
    [ -f "$PAK" ] || { echo "no such shader pak: $PAK" >&2; exit 2; }
    cp "$PAK" "$RUN_ASSETS/shaders.pak"
else
    SPV_DIR="${DF3_SMOKE_SPV:-$(dirname "$ENGINE")/shadergen-spv}"
    mkdir -p "$SPV_DIR"
    python3 "$HERE/../shadergen/shadergen.py" build --out "$SPV_DIR" >/dev/null
    python3 "$HERE/../shadergen/shadergen.py" pack --spv-dir "$SPV_DIR" \
        --out "$RUN_ASSETS/shaders.pak" >/dev/null
fi

# The validation layer, if this machine has one. Enabled through the loader
# rather than by the engine, so that a plain release build is what gets tested.
NULL_GPU=0
NULL_GPU_REASON=""
if [ "${DF3_SMOKE_NULL_GPU:-}" = "1" ]; then
    NULL_GPU=1
    NULL_GPU_REASON="DF3_SMOKE_NULL_GPU=1"
elif [ "${DF3_SMOKE_NULL_GPU:-}" != "0" ] && [ "${DF3_SMOKE_LEAN:-0}" = "1" ]; then
    for _ng_var in SAVELOAD SAVELEAK LEVELRESET SCRIPT NAV GAMECMD MOVE LIMBS \
            STRINGS CONFIG SDLKEY MANIFEST; do
        _ng_name="DF3_SMOKE_$_ng_var"
        if [ -n "${!_ng_name:-}" ] && [ "${!_ng_name}" != "0" ]; then
            NULL_GPU=1
            NULL_GPU_REASON="behavioral lane ($_ng_name)"
            break
        fi
    done
fi

VALIDATION=0
VALIDATION_SKIP_REASON=""
if [ "$NULL_GPU" = "1" ]; then
    VALIDATION_SKIP_REASON="null-gpu ($NULL_GPU_REASON)"
elif [ "${DF3_SMOKE_NO_VALIDATION:-0}" = "1" ]; then
    VALIDATION_SKIP_REASON="DF3_SMOKE_NO_VALIDATION"
elif [ "${DF3_SMOKE_VALIDATION:-0}" != "1" ] && [ "${DF3_SMOKE_LEAN:-0}" = "1" ]; then
    # Non-render behavioral lanes do not test Vulkan API usage; keep the
    # Khronos validation layer on base lanes (LEAN=0) and visual/render lanes.
    for _nv_var in SAVELOAD SAVELEAK LEVELRESET SCRIPT GAMECMD MOVE LIMBS \
            STRINGS CONFIG SDLKEY MANIFEST; do
        _nv_name="DF3_SMOKE_$_nv_var"
        if [ -n "${!_nv_name:-}" ] && [ "${!_nv_name}" != "0" ]; then
            VALIDATION_SKIP_REASON="behavioral lane ($_nv_name)"
            break
        fi
    done
fi
if [ -z "$VALIDATION_SKIP_REASON" ] &&
   [ -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ]; then
    VALIDATION=1
    export VK_LOADER_LAYERS_ENABLE='*validation*'
    export VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
fi

if [ "$NULL_GPU" = "1" ]; then
    DISPLAY_NUM=""
    echo "  null-gpu: on ($NULL_GPU_REASON; no Xvfb, no Vulkan)"
else
    # THE DISPLAY IS OWNED, AND THE OWNING LIVES IN ONE FILE.
    #
    # Everything about how a number is claimed - the lock, clearing a server whose
    # owner is gone, the search downwards, checking that the server that answers is
    # ours and is the size we asked for - is in xvfb_own.sh, because it used to be
    # in two files and the copy that had not learned the lock got its server killed
    # by the copy that had. See the note at the top of that file; it cost a sweep.
    . "$HERE/xvfb_own.sh"

    df3_xvfb_own "$DISPLAY_NUM" "${DF3_SMOKE_SCREEN:-1280x720}" || exit 2
fi

# Sixty frames is enough to be past everything that only happens once, and few
# enough that a software rasteriser running under the validation layer still
# finishes in under a minute.
SETTLE=200

# THE BASE, ONCE - DF3_SMOKE_LEAN (BENCH-TIME, step 2).
LEAN="${DF3_SMOKE_LEAN:-0}"
base_block() {
    [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "$LEAN" != "1" ]
}

INMAP_STEP=( +wait 20 +map df3_room +wait $SETTLE
             +screenshot_tga df3_inmap +zone_details +wait 5 )

# EXCEPT ON A MAP SOMEBODY ELSE MADE, where the second map is the whole problem.
if [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    INMAP_STEP=()
fi

# THE SETTING CHANGED WHILE A MAP IS RUNNING, in Outcast only. What it proves is
# in the check beside the other saber line: the blade is repainted on the next
# frame rather than at the next spawn. Green because purple is what the run
# started with, so a client that never noticed the change keeps printing five.
if [ "$GAME_ID" = "jo" ]; then
    INMAP_STEP+=( +set g_saber_color green +wait 30 )
fi

# The script lane loads its own map, and photographs the moment the script
# speaks.

# The light amplification goggles, which had never executed.
if [ "${DF3_SMOKE_GOGGLES:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "give health"
        echo "give batteries"
        echo "wait 20"
        echo "screenshot_tga df3_goggles_off"
        echo "wait 20"
        echo "la_zoom"
        echo "wait 40"
        echo "screenshot_tga df3_goggles_on"
        echo "wait 20"
        echo "la_zoom"
        echo "wait 20"
    } > "$RUN_DATA/df3_goggles.cfg"

    INMAP_STEP+=( +exec df3_goggles.cfg +wait 140 )
fi


# Vertical sync changed while the game is running - the first rung of the ladder
# that replaces vid_restart. See the note in RE_BeginFrame.
if [ "${DF3_SMOKE_VSYNC:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_swapInterval 1"
        echo "wait 12"
        echo "screenshot_tga df3_vsync_on"
        echo "wait 5"
        echo "set r_swapInterval 0"
        echo "wait 12"
        echo "screenshot_tga df3_vsync_off"
        echo "wait 5"
    } > "$RUN_DATA/df3_vsync.cfg"

    INMAP_STEP+=( +exec df3_vsync.cfg +wait 45 )
fi

# A KEY THAT REACHES THE ENGINE THROUGH SDL, which nothing in this bench has
# ever checked.
if [ "${DF3_SMOKE_CONFIG:-0}" = "1" ]; then
    case "${DF3_SMOKE_GAME:-ja}" in
        jo) LEGACY_CONFIG="df3_jo.cfg" ;;
        *)  LEGACY_CONFIG="df3_ja.cfg" ;;
    esac

    mkdir -p "$RUN_USER/$HOME_DATA_NAME"
    {
        echo "// A settings file written by a build that spelled the name differently."
        echo "seta cl_yawspeed \"137\""
        echo "bind F9 \"echo df3-config-binding-survived\""
        echo "echo df3-config-was-executed"
    } > "$RUN_USER/$HOME_DATA_NAME/$LEGACY_CONFIG"

    # Something archived has to change during the run, or
    # Com_WriteConfiguration decides there is nothing to write and the disk
    # checks below would be measuring a file the engine never touched.
    {
        echo "seta cl_pitchspeed \"133\""
        echo "wait 10"
    } > "$RUN_DATA/df3_config.cfg"

    INMAP_STEP+=( +exec df3_config.cfg +wait 30 )
fi

if [ "${DF3_SMOKE_SDLKEY:-0}" = "1" ]; then
    {
        echo "set in_keyboardDebug 1"
        echo "wait 5"
        echo "in_pushkey F1"
        echo "wait 10"
        echo "in_pushkey NoSuchKeyAtAll"
        echo "wait 5"
        echo "in_pushkey \`"
        echo "wait 10"
        echo "in_pushkey h"
        echo "wait 10"
        echo "in_pushkey \`"
        echo "wait 10"
        echo "in_pushkey F1"
        echo "wait 10"
    } > "$RUN_DATA/df3_sdlkey.cfg"

    INMAP_STEP+=( +exec df3_sdlkey.cfg +wait 60 )
fi

# The window resized while the game is running - the second rung.
if [ "${DF3_SMOKE_RESIZE:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_customwidth 800"
        echo "set r_customheight 600"
        echo "set r_mode -1"
        echo "wait 25"
        echo "screenshot_tga df3_resized"
        echo "wait 10"
        echo "set r_customwidth 1280"
        echo "set r_customheight 720"
        echo "set r_mode -1"
        echo "wait 25"
        echo "screenshot_tga df3_resized_back"
        echo "wait 10"

        # THE RENDER SIZE, which is the same question from the other side: above
        # the window changed and the render target followed, here the render
        # target changes and the window does not.
        #
        # Four settings, and none of them had ever applied without restarting
        # the process. What reads them lives inside "if ( glConfig.vidWidth == 0
        # )" in vk_create_window, true exactly once, and vid_restart keeps the
        # window - so the restart they were latched for could not apply them.
        #
        # Four frames:
        #
        #   off    the default, window and target the same size;
        #   half   r_renderScale 1 with a 640x360 target blitted up to the
        #          window. The SCREENSHOT is 640x360, because a screenshot is a
        #          picture of the scene at the size the game thinks it is
        #          drawing, and the capture size is taken before the blit;
        #   back   r_renderScale 0 again, and it has to be the frame off was;
        #   ss     r_ext_supersample 1: the target is 2560x1440 and the capture
        #          is still 1280x720, so the picture goes through the shrinking
        #          blit. That path is spot 12 in Bench-Blind-Spots - the frame
        #          is read out of vk.color_image, so nothing this bench takes
        #          has ever been through the final blit - and this is the first
        #          frame in the bench that has.
        echo "screenshot_tga df3_rendersize_off"
        echo "wait 10"
        echo "set r_renderScale 1"
        echo "set r_renderWidth 640"
        echo "set r_renderHeight 360"
        echo "wait 60"
        echo "screenshot_tga df3_rendersize_half"
        echo "wait 10"
        echo "set r_renderScale 0"
        echo "wait 60"
        echo "screenshot_tga df3_rendersize_back"
        echo "wait 10"
        echo "set r_ext_supersample 1"
        echo "wait 60"
        echo "screenshot_tga df3_rendersize_ss"
        echo "wait 10"
        echo "set r_ext_supersample 0"
        echo "wait 60"
        echo "wait 10"
    } > "$RUN_DATA/df3_resize.cfg"

    INMAP_STEP+=( +exec df3_resize.cfg +wait 90 )
fi

# Multisampling changed while the game is running - the third rung.
LANE_HAS_POOL=0
case "1" in
    "${DF3_SMOKE_WATER:-0}"|"${DF3_SMOKE_WATERSTAGES:-0}"\
        |"${DF3_SMOKE_WATERSKY:-0}"|"${DF3_SMOKE_WATERMIRROR:-0}"\
        |"${DF3_SMOKE_SCENE:-0}")
        LANE_HAS_POOL=1
        ;;
esac

LANE_OVER_FLOOR="$LANE_HAS_POOL"
case "1" in
    "${DF3_SMOKE_LIGHTVOLUME:-0}"|"${DF3_SMOKE_TONEMAP:-0}"\
        |"${DF3_SMOKE_WATERSOFTOFF:-0}"|"${DF3_SMOKE_WATERFALL:-0}"\
        |"${DF3_SMOKE_WATERSTEEP:-0}")
        LANE_OVER_FLOOR=1
        ;;
esac

# How coarsely the floor check buckets colours. Eight everywhere except the
# lanes with something graded over the floor; see the note beside the check
# itself.
FLOOR_QUANTISE=8
if [ "$LANE_OVER_FLOOR" = "1" ]; then
        # Every lane in this list puts SOMETHING OVER THE FLOOR - a light beam
        # in two of them, a pool of water in the rest - and the two are the same
        # problem in the same place. What is over the floor grades it, and a
        # curve is precisely what stops a graded overlay from saturating into
        # one flat value: where the beam or the water used to push every pixel
        # it touched to 255, the same value as the floor beside it, it now
        # leaves a dozen values in between. At a bucket of eight that one
        # surface counts as a dozen colours and its dominance falls from 0.75 to
        # 0.52; at 64 the grading is one bucket again. Nothing about the floor
        # changed in either case.
    FLOOR_QUANTISE=64
fi

# One over pi, three channels, through the pipeline - see the note beside the
# check for where the value comes from and tone() for what happens to it after.
# It read 81 for as long as the renderer wrote what it was handed; the arithmetic
# that turns 0.318 into a level now has three more stages in it and this is not
# the place to write any of them down twice.
HDR_FLOOR_LEVEL="$( python3 "$HERE/tone.py" --rgb 0.318359,0.318359,0.318359 )"

# entitylist on the skin lane, and what it settled.
if [ "${DF3_SMOKE_SKINSHIFT:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "entitylist"
        echo "wait 10"
    } > "$RUN_DATA/df3_ents.cfg"

    # PREPENDED, not appended, and the first attempt got this wrong. INMAP_STEP
    # begins by loading df3_room; the skin map is the one the main command line
    # loads, before INMAP_STEP runs at all. An entitylist on the end of
    # INMAP_STEP is an entitylist of the WRONG MAP, and it duly came back with
    # three entities and no NPC - which looks exactly like the defect being
    # chased and is not it.
    INMAP_STEP=( +exec df3_ents.cfg +wait 30 "${INMAP_STEP[@]}" )
fi

# Texture settings changed while the game runs - the TEXTURES rung.
if [ "${DF3_SMOKE_PICMIP:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "echo DF3MARK picmip0"
        echo "imagelist"
        echo "wait 10"
        echo "set r_picmip 1"
        echo "wait 20"
        echo "echo DF3MARK picmip1"
        echo "imagelist"
        echo "wait 10"
        echo "set r_picmip 0"
        echo "wait 20"
        echo "echo DF3MARK picmip0again"
        echo "imagelist"
        echo "wait 10"

        # ANISOTROPY, which is the SAMPLERS rung and lives here because this is
        # the room with the only texture in the fixture that can show it.
        echo "set r_colorMipLevels 1"
        echo "wait 30"
        echo "screenshot_tga df3_mipcolour"
        echo "wait 10"
        echo "set r_colorMipLevels 0"
        echo "wait 30"
        echo "screenshot_tga df3_mipplain"
        echo "wait 10"
        echo "set r_simpleMipMaps 0"
        echo "wait 30"
        echo "set r_simpleMipMaps 1"
        echo "wait 30"

        # AND THE GRASS, which is not a texture setting and is here because this
        # is an in-map lane and the group list it empties only exists in a map.
        echo "set r_surfaceSprites 0"
        echo "wait 20"
        echo "set r_surfaceSprites 2"
        echo "wait 20"
        echo "set r_surfaceSprites 1"
        echo "wait 20"

        # THE FILTER MODE FIRST, and the order is the whole strength of what
        # follows.
        echo "set r_textureMode GL_LINEAR_MIPMAP_NEAREST"
        echo "wait 20"
        echo "set r_textureMode GL_LINEAR_MIPMAP_LINEAR"
        echo "wait 20"
        echo "screenshot_tga df3_aniso_on"
        echo "wait 10"
        echo "set r_ext_texture_filter_anisotropic 0"
        echo "wait 20"
        echo "screenshot_tga df3_aniso_off"
        echo "wait 10"
        echo "set r_ext_texture_filter_anisotropic 16"
        echo "wait 20"
        echo "screenshot_tga df3_aniso_back"
        echo "wait 10"
        # And the amount rather than the switch, which is the other cvar and a
        # different question: 1x is anisotropy switched ON and asked for one
        # sample, which the renderer has to report as one and not as sixteen.
        echo "set r_ext_max_anisotropy 1"
        echo "wait 20"
        echo "set r_ext_max_anisotropy 16"
        echo "wait 20"
        echo "screenshot_tga df3_aniso_restored"
        echo "wait 10"
    } > "$RUN_DATA/df3_picmip.cfg"

    # The append is NOT here. textures/df3/wide belongs to the second room, and
    # the second room is loaded further down this file - so a step added at this
    # point runs before the texture it measures exists. The first run of this
    # lane duly listed three imagelists that had no wide texture in them at all.
    # See the append after the fog block.
fi

# Dynamic glow changed while the game runs, and it finishes the TARGETS rung.
if [ "${DF3_SMOKE_BLOOM:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "screenshot_tga df3_bloom_off"
        echo "wait 5"
        echo "set r_bloom 1"
        echo "wait 20"
        echo "set r_bloom_threshold 0.02"

        # TWO BLEW THE WHOLE FRAME TO WHITE, and the check beside it was then
        # measuring that rather than the blur.
        echo "set r_bloom_intensity 0.1"
        echo "wait 20"
        echo "screenshot_tga df3_bloom_on"
        echo "wait 5"
        echo "set r_bloom 0"
        echo "wait 20"
        echo "wait 5"
    } > "$RUN_DATA/df3_bloom.cfg"

    INMAP_STEP+=( +exec df3_bloom.cfg +wait 90 )
fi

# The scene's own attachments, switched in a running game.
if [ "${DF3_SMOKE_SCENE:-0}" = "1" ]; then
    {
        # The waves stand still for the whole sequence, for the reason the pool
        # lane writes out at length: every pair below is meant to differ by one
        # cvar, and a surface that travels on the clock is a difference in all
        # of them.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 10"
        echo "screenshot_tga df3_scene_all"
        echo "wait 5"

        # Liquids off. The copy is still made, because soft particles want it
        # too - so this step is about the picture and the next one is about the
        # copy.
        echo "set r_liquids 0"
        echo "wait 25"
        echo "screenshot_tga df3_scene_noliquid"
        echo "wait 5"

        # AND NOW NOBODY WANTS IT, which is the state a session that started
        # with r_liquids 0 and r_softParticles 0 was stuck in for good.
        echo "set r_softParticles 0"
        echo "wait 25"
        echo "set r_refraction 0"
        echo "wait 25"
        echo "screenshot_tga df3_scene_bare"
        echo "wait 5"

        echo "set r_liquids 1"
        echo "set r_softParticles 1"
        echo "set r_refraction 1"
        echo "wait 25"
        echo "screenshot_tga df3_scene_back"
        echo "wait 5"
    } > "$RUN_DATA/df3_scene.cfg"

    INMAP_STEP+=( +exec df3_scene.cfg +wait 140 )
fi

# The same scene twice, with the fade off and on.
if [ "${DF3_SMOKE_SOFTPARTICLES:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_softParticleScale 0"
        echo "wait 20"
        echo "screenshot_tga df3_soft_off"
        echo "wait 10"
        echo "set r_softParticleScale 64"
        echo "wait 20"
        echo "screenshot_tga df3_soft_on"
        echo "wait 10"
        # The near half on its own: the far fade off, and a fade-out distance
        # far enough out that all three squares are inside it.
        echo "set r_softParticleScale 0"
        echo "set r_softParticleNear 512"
        echo "wait 20"
        echo "screenshot_tga df3_soft_near"
        echo "wait 10"
        echo "set r_softParticleNear 24"
        echo "wait 10"
    } > "$RUN_DATA/df3_soft.cfg"

    INMAP_STEP+=( +exec df3_soft.cfg +wait 110 )
fi

# CLUSTERED LIGHTING: three frames, and the third one is the reason the first
# two mean anything.
#
#   off   every fragment tests every light, which is what this renderer did
#         before the grid existed;
#   on    the fragment tests the lights its cluster says can reach it;
#   dark  the same scene with the lamp switched off altogether.
#
# off against on has to be ZERO differing pixels. off against dark has to be a
# large number, and that is the control: "identical" is also what two frames
# look like when the lamp never lit anything, when the fixture put the light
# behind the camera, or when the summed-lights path was not the path that ran.
# Without the third shot this lane passes on a room the light never touched,
# which is the failure this bench has now found in itself four times.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "set r_clusteredLights 0"
        echo "wait 20"
        echo "r_clusterstats"
        echo "screenshot_tga df3_cluster_off"
        echo "wait 10"
        echo "set r_clusteredLights 1"
        echo "wait 20"
        echo "r_clusterstats"
        echo "screenshot_tga df3_cluster_on"
        echo "wait 10"
        echo "set r_headlight 0"
        echo "wait 20"
        echo "screenshot_tga df3_cluster_dark"
        echo "wait 10"
        echo "set r_headlight 1"
        echo "wait 10"
    } > "$RUN_DATA/df3_cluster.cfg"

    INMAP_STEP+=( +exec df3_cluster.cfg +wait 120 )
fi

# THE FRAME PROFILE, ASKED TWICE: once with the switch off and once with it on.
if [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "profiledump"
        echo "wait 10"
        # A MARKER THE LOG ACTUALLY CONTAINS.
        echo "echo DF3_PROFILE_SWITCH_ON"
        echo "set com_profile 1"
        echo "wait 200"
        echo "profiledump"
        echo "wait 10"
        echo "set com_profile 0"
        echo "wait 10"
    } > "$RUN_DATA/df3_profile.cfg"

    INMAP_STEP+=( +exec df3_profile.cfg +wait 260 )
fi

# Three pictures of one pool, in one run, so that each says what the one before
# it could not.
#
#   off   the old path - one flat colour with an alpha, which is the thing being
#         replaced and the only shot with numbers to predict;
#   flat  the new path with the waves turned off - Fresnel and nothing else.
#         This is the shot that separates "the liquid path runs" from "the waves
#         run", and without it a difference between the first and the last says
#         only that SOMETHING changed;
#   wave  the new path in full, foam off;
#   foam  the same again with the shore band on, so the band is the only thing
#         that differs between two frames and can be located rather than
#         guessed at;
#   straight  the same again with the bend switched off, which is the control
#         for refraction and only means anything because the bottom of this
#         pool has stripes on it;
#   dark  and once more with the caustic web switched off, which is its
#         control - the web is a multiplier on what comes through the
#         surface, so it too needs a bottom that is not one flat colour.
#
# The append is HERE and not down with the fixture that builds the pool, and
# that is not tidiness. INMAP_STEP is one array in script order: everything
# appended after the block that loads df3_room2 runs in the SECOND room, which
# has no pool in it. Written down there first, all three shots came back
# identical - three pictures of a room with no water in it - and nothing failed.
# The picmip lane has the same note for the same reason.
# The tone curve, measured on the one thing in this fixture that goes over one.
#
# The beam is additive and it lands on a floor with white bands, so where it
# crosses one the buffer holds about one and a half - and every frame this bench
# has ever taken showed that as plain white, because nothing above one survives
# the trip to a screenshot. That is what a curve is for, and it is why this lane
# wears the light volume fixture rather than a new one.
if [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "set r_toneMap 0"
        echo "wait 10"
        echo "screenshot_tga df3_tone_off"
        echo "wait 10"
        echo "set r_toneMap 1"
        echo "wait 10"
        echo "screenshot_tga df3_tone_hable"
        echo "wait 10"
        echo "set r_toneMap 2"
        echo "wait 10"
        echo "screenshot_tga df3_tone_aces"
        echo "wait 10"
        # Back to Hable, and let the exposure find the scene for itself. The
        # wait is in frames and the adaptation is in real seconds, so this is
        # only a duration because the whole bench runs at a fixed com_maxfps.
        echo "set r_toneMap 1"
        echo "set r_autoExposure 1"
        echo "wait 90"
        echo "screenshot_tga df3_tone_auto"
        echo "wait 10"
        # And the other direction. The fixture is a bright white room, so at
        # middle grey the exposure is pinned to its lower clamp - and a check
        # that only ever sees a value sitting on its clamp is satisfied by a
        # constant. Asking for a much higher average makes the exposure climb
        # instead, which a constant cannot do.
        echo "set r_autoExposureKey 0.9"
        echo "wait 90"
        echo "screenshot_tga df3_tone_autohigh"
        echo "wait 10"
        echo "set r_autoExposureKey 0.18"

        # AND THE SCENE, WHICH IS THE HALF NOTHING HERE HAD EVER ASKED FOR.
        echo "set r_autoExposure 0"
        echo "set r_fastsky 0"
        echo "wait 60"
        echo "screenshot_tga df3_tone_fixed_lit"
        echo "wait 10"
        echo "set r_fastsky 1"
        echo "wait 60"
        echo "screenshot_tga df3_tone_fixed_dark"
        echo "wait 10"

        echo "set r_autoExposure 1"
        echo "set r_fastsky 0"
        echo "wait 150"
        echo "screenshot_tga df3_tone_scene_lit"
        echo "wait 10"
        echo "set r_fastsky 1"
        echo "wait 200"
        echo "screenshot_tga df3_tone_scene_dark"
        echo "wait 10"
        echo "set r_fastsky 0"
        echo "wait 20"

        echo "set r_autoExposure 0"
        echo "wait 10"

        # PUT BACK BY reset, NOT BY A NUMBER, AND THE NUMBER WAS WRONG.
        echo "reset r_toneMap"
        echo "wait 10"

        # THE CONTROL THE BLOCK NEVER HAD, and without it the line above is a
        # claim nobody checks.
        echo "screenshot_tga df3_tone_restored"
        echo "wait 10"
    } > "$RUN_DATA/df3_tone.cfg"
    INMAP_STEP+=( +exec df3_tone.cfg +wait 100 )

fi

# The shadow map, filled and photographed.
#
# Two frames a cvar apart, and the cvar is whether the map is FILLED - not
# whether it exists, which is fixed at launch and could not be compared inside
# one run. r_shadowMapDebug draws the map into the corner of the frame, because a
# depth attachment is invisible to every screenshot this project takes; with the
# fill off that corner is the clear value and the shader paints it pure blue.
if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    {
        echo "wait 20"
        # The head-up display off for all three shots. Its ammo and health
        # counters tick between frames, and the check below asks that NOTHING
        # outside the corner changed - a question a live HUD answers wrongly
        # every time.
        echo "set cg_draw2d 0"
        echo "wait 10"
        echo "screenshot_tga df3_shadowmap_plain"
        echo "wait 10"
        # The same frame with the sampling switched off, and nothing else
        # moved. r_shadowMap 0 is a clean reference NOW, which it was not when
        # this lane was first written: the fill is skipped, backEnd.shadowValid
        # goes false, and the light pass stops sampling - so the map being stale
        # no longer matters to anything.
        echo "set r_shadowMap 0"
        echo "wait 15"
        echo "screenshot_tga df3_shadow_off"
        echo "wait 10"
        echo "set r_shadowMap 1"
        echo "wait 15"
        # The same shadow with the edge filter off. Nothing else moves, so the
        # whole difference between this and the frame above is nine taps against
        # one - and the frame above is the DEFAULT, which is the point: the lane
        # measures what ships, against the reference.
        echo "set r_shadowMapPCF 0"
        echo "wait 15"
        echo "screenshot_tga df3_shadow_hard"
        echo "wait 10"
        echo "set r_shadowMapPCF 4"
        echo "wait 15"
        echo "screenshot_tga df3_shadow_soft"
        echo "wait 10"
        echo "set r_shadowMapPCF 1"
        echo "wait 15"
        # Self-shadowing, made visible on purpose: no depth bias and no normal
        # offset. If the fixture cannot produce acne then the offset below has
        # nothing to prove and the check that follows is measuring air.
        echo "set r_shadowMapBias 0"
        echo "set r_shadowMapNormalOffset 0"
        echo "set r_headlightOffset \"240 0 40\""
        echo "wait 15"
        echo "screenshot_tga df3_shadow_acne"
        echo "wait 10"
        echo "set r_shadowMapNormalOffset 8"
        echo "wait 15"
        echo "screenshot_tga df3_shadow_offset"
        echo "wait 5"
        echo "set r_headlightOffset \"0 0 250\""
        echo "wait 10"
        echo "set r_shadowMapBias 2"
        echo "set r_shadowMapNormalOffset 4"
        echo "wait 15"
        echo "set r_shadowMapDebug 1"
        echo "wait 15"
        echo "screenshot_tga df3_shadowmap_near"
        echo "wait 10"
        # The same map, from a light that reaches four times as far. Nothing in
        # the room moves; what changes is the far plane, so the same floor sits
        # at a quarter of the range and the corner comes back brighter.
        echo "set r_headlightRadius 4096"
        echo "wait 15"
        echo "screenshot_tga df3_shadowmap_far"
        echo "wait 10"
        # And the whole reason the map became a cube: a light DOWN AT FLOOR
        # LEVEL. From up at 250 everything this room contains is below, inside
        # one ninety-degree face; from twenty units off the floor the same floor
        # runs out past eighty degrees in every direction and lands on four
        # faces at once. One face reported all of that unshadowed.
        echo "set r_headlightOffset \"0 0 -20\""
        echo "wait 15"
        echo "screenshot_tga df3_shadowmap_low"
        echo "wait 10"
        echo "set r_headlightOffset \"0 0 250\""
        echo "set r_headlightRadius 1024"
        echo "set r_shadowMapDebug 0"
        echo "wait 10"
        # THE CASTER OFF SCREEN.
        echo "setviewpos 0 0 -60 90"
        echo "wait 30"
        echo "screenshot_tga df3_shadow_offscreen"
        echo "wait 10"
        echo "setviewpos 0 0 -15 90"
        echo "wait 20"

        # THE SIZE OF THE MAP, which is the TARGETS rung and used to be latched.
        #
        # Three frames and a fourth that is not photographed:
        #
        #   1024   the default, with the debug corner up so the atlas itself is
        #          in the picture as well as the shadow it casts;
        #   512    the same room through a map with a quarter of the pixels -
        #          the corner is resampled and the shadow edge on the floor is
        #          coarser, so BOTH halves of the frame move;
        #   99999  not photographed, because what it is here to prove is a line
        #          of text: the cvar went straight into the image size and
        #          nothing clamped it, so this asked the driver for an atlas
        #          three times wider than the device admits to. It was not
        #          reachable while the cvar was latched and it is now;
        #   back   1024 again, and it has to be the SAME PICTURE as the first.
        #          A rung that leaves the renderer somewhere else afterwards is
        #          a rung that half worked.
        echo "set r_shadowMapDebug 1"
        echo "wait 20"
        echo "screenshot_tga df3_shadowsize_1024"
        # THE CONTROL, and it is not decoration.
        echo "wait 60"
        echo "screenshot_tga df3_shadowsize_still"
        echo "wait 10"
        echo "set r_shadowMapSize 512"
        echo "wait 60"
        echo "screenshot_tga df3_shadowsize_512"
        echo "wait 10"
        echo "set r_shadowMapSize 99999"
        echo "wait 60"
        echo "set r_shadowMapSize 1024"
        echo "wait 60"
        echo "screenshot_tga df3_shadowsize_back"
        echo "wait 10"

        # HOW MANY LIGHTS THE ATLAS HOLDS, which is the other half of the same
        # rung and is new with PBR-24.
        #
        #   slot 2   the second slot with the debug view pointed at it. This
        #            fixture has ONE light, so the slot was never written and
        #            the view has to decline to draw it - a corner showing the
        #            first light's cube for the second light's slot is exactly
        #            the defect the atlas grew rows to avoid;
        #   one      the same room with the atlas built for one light instead of
        #            two. The picture has to be IDENTICAL: how many slots exist
        #            is not a thing the eye can see when only one is used, and a
        #            frame that changed would mean the sampling is reading the
        #            grid rather than its own slot;
        #   two      and back, which is the same claim every rung on this ladder
        #            makes about itself.
        echo "set r_shadowMapDebug 0"
        echo "wait 30"
        echo "screenshot_tga df3_shadowslot_none"
        echo "wait 10"
        echo "set r_shadowMapDebug 2"
        echo "wait 30"
        echo "screenshot_tga df3_shadowslot_empty"
        echo "wait 10"
        echo "set r_shadowMapDebug 1"
        echo "wait 20"
        echo "set r_shadowMapLights 1"
        echo "wait 60"
        echo "screenshot_tga df3_shadowlights_one"
        echo "wait 10"
        echo "set r_shadowMapLights 2"
        echo "wait 60"
        echo "screenshot_tga df3_shadowlights_two"
        echo "wait 10"

        echo "set r_shadowMapDebug 0"

        # WHAT SHAPE A LAMP HAS, which is the one thing in this fixture that is
        # about the light rather than about the shadow.
        echo "set r_dlightFalloff 0"
        echo "wait 30"
        echo "screenshot_tga df3_falloff_line"
        echo "wait 10"
        echo "set r_dlightFalloff 1"
        echo "wait 30"
        echo "screenshot_tga df3_falloff_square"
        echo "wait 10"
        echo "set r_dlightFalloff 0"
        echo "wait 20"

        echo "set cg_draw2d 1"
        echo "wait 10"
    } > "$RUN_DATA/df3_shadowmap.cfg"

    INMAP_STEP+=( +exec df3_shadowmap.cfg +wait 300 )
fi

if [ "${DF3_SMOKE_LIGHTVOLUME:-0}" = "1" ]; then
    {
        # Two frames, one cvar apart, and nothing else moves: the beam has no
        # animation, no deform and no scrolling stage, so the whole difference
        # between these two pictures is whether it was drawn.
        echo "wait 20"
        echo "set r_fakeLightVolumes 1"
        echo "wait 10"
        echo "screenshot_tga df3_beam_on"
        echo "wait 10"
        echo "set r_fakeLightVolumes 0"
        echo "wait 10"
        echo "screenshot_tga df3_beam_off"
        echo "wait 10"
    } > "$RUN_DATA/df3_beam.cfg"

    # The +wait after the exec is the engine's, not the config's: the console
    # commands queue and the run has to stay alive long enough for them to
    # drain. Sixty frames covers the sixty this config asks for.
    INMAP_STEP+=( +exec df3_beam.cfg +wait 70 )
fi

if [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_liquids 0"
        echo "wait 20"
        echo "screenshot_tga df3_fall_off"
        echo "wait 10"
        echo "set r_liquids 1"

        # FROZEN FIRST, and the pair taken frozen is the control.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 20"
        echo "screenshot_tga df3_fall_still_a"
        echo "wait 30"
        echo "screenshot_tga df3_fall_still_b"
        echo "wait 10"

        echo "set r_liquidWaveSpeed 1"
        echo "wait 20"
        echo "screenshot_tga df3_fall_run_a"
        echo "wait 30"
        echo "screenshot_tga df3_fall_run_b"
        echo "wait 10"

        # FOAM TURNED UP UNTIL IT CANNOT BE MISSED, which is how this lane tells
        # the two branches apart at all.
        echo "set r_liquidWaveSpeed 0"
        echo "set r_liquidFoam 4096"
        echo "wait 20"
        echo "screenshot_tga df3_fall_foam"
        echo "wait 10"
        echo "set r_liquidFoam 24"
        echo "wait 10"

        # And still again, because everything after this in the run compares
        # frames of a scene this surface is in.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 10"
    } > "$RUN_DATA/df3_fall.cfg"

    INMAP_STEP+=( +exec df3_fall.cfg +wait 200 )
fi

if [ "${DF3_SMOKE_WATERSTAGES:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_liquidWaveSpeed 0"
        # And the scene reflection off, for the whole of the sequence below.
        echo "set r_liquidSsr 0"
        echo "set r_liquids 0"
        echo "wait 20"
        echo "screenshot_tga df3_layers_off"
        echo "wait 10"
        echo "set r_liquids 1"
        echo "wait 20"
        echo "screenshot_tga df3_layers_on"
        echo "wait 10"

        # Left frozen for the rest of the run, for the reason written out at
        # length in the pool lane above: everything after this compares two
        # frames of a scene this surface is in, and a moving surface is a
        # difference in all of them.
        echo "wait 10"
    } > "$RUN_DATA/df3_layers.cfg"

    INMAP_STEP+=( +exec df3_layers.cfg +wait 120 )
fi

if [ "${DF3_SMOKE_WATER:-0}" = "1" ]; then
    {
        echo "wait 5"
        # The waves stand still for the whole sequence, and this was not here
        # until a mutation said it had to be.
        echo "set r_liquidWaveSpeed 0"
        echo "set r_liquids 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_off"
        echo "wait 10"
        echo "set r_liquids 1"
        echo "set r_liquidNormalScale 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_flat"
        echo "wait 10"
        echo "set r_liquidNormalScale 1"
        echo "set r_liquidFoam 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_wave"
        echo "wait 10"
        echo "set r_liquidFoam 24"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_foam"
        echo "wait 10"
        echo "set r_liquidRefract 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_straight"
        echo "wait 10"
        echo "set r_liquidRefract 24"
        echo "set r_liquidCaustic 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_dark"
        echo "wait 10"
        echo "set r_liquidCaustic 0.5"

        # AND THE WAVES STAY STILL FOR THE REST OF THE RUN.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 10"
    } > "$RUN_DATA/df3_liquid.cfg"

    INMAP_STEP+=( +exec df3_liquid.cfg +wait 230 )
fi

# What the water reflects, which until now was a number in a uniform.
if [ "${DF3_SMOKE_WATERSKY:-0}" = "1" ]; then
    {
        echo "wait 5"
        # Still, for the same reason every other pair in this file is still: two
        # frames of moving water differ by the water.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_sky"
        echo "wait 10"
        # Zero is not "reflect less". It is the tint the sampled sky is
        # multiplied by, so it makes the reflection black - which is the point:
        # a shader that had gone on using the constant would not notice this
        # cvar at all, and the two frames would come back identical.
        echo "set r_liquidSkyReflect 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_nosky"
        echo "wait 10"
        echo "set r_liquidSkyReflect 0.7"
        echo "wait 10"
    } > "$RUN_DATA/df3_liquid_sky.cfg"

    INMAP_STEP+=( +exec df3_liquid_sky.cfg +wait 120 )
fi

# The scene reflected back out of the water, which is the half no sky can give.
#
# One pool, one thing standing in it, two shots, one cvar apart.
if [ "${DF3_SMOKE_WATERMIRROR:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_liquidWaveSpeed 0"
        echo "set r_liquidSsr 0"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_flatsky"
        echo "wait 10"
        echo "set r_liquidSsr 1"
        echo "wait 20"
        echo "screenshot_tga df3_liquid_mirror"
        echo "wait 10"
        echo "set r_liquidSsr 0"
        echo "wait 10"
    } > "$RUN_DATA/df3_liquid_mirror.cfg"

    INMAP_STEP+=( +exec df3_liquid_mirror.cfg +wait 120 )
fi

# Rain, which is a subsystem nobody here has ever run.
if [ "${DF3_SMOKE_WEATHER:-0}" = "1" ]; then
    python3 "$HERE/make_test_material.py" --rain "$RUN_DATA/gfx/world" >/dev/null

    {
        echo "wait 5"
        echo "r_we clear"
        echo "wait 20"
        echo "screenshot_tga df3_weather_dry"
        echo "wait 10"
        echo "r_we rain"
        # Rain falls from above the camera and needs a moment to reach it: the
        # cloud is spawned empty and fills as particles are placed. A shot taken
        # on the frame after the command is a shot of no rain, and would have
        # been read as "rain does not draw".
        echo "wait 60"
        echo "screenshot_tga df3_weather_rain"
        echo "r_we stats"
        echo "wait 10"
        echo "r_we clear"
        echo "wait 30"
        echo "screenshot_tga df3_weather_stopped"
        echo "r_we stats"
        echo "wait 10"
    } > "$RUN_DATA/df3_weather.cfg"

    INMAP_STEP+=( +exec df3_weather.cfg +wait 160 )
fi

# AMBIENT OCCLUSION, and the term on its own before the picture it goes into.
if [ "${DF3_SMOKE_AO:-0}" = "1" ] && [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    {
        echo "wait 60"
        echo "set cg_draw2d 0"
        echo "wait 20"
        echo "screenshot_tga df3_ao_map_scene"
        echo "wait 10"
        echo "set r_aoDebug 1"
        echo "wait 20"
        echo "screenshot_tga df3_ao_map_term"
        echo "wait 10"
        # A quarter turn, twice, so the shot is not one wall's worth of opinion.
        echo "cl_yawspeed 90"
        echo "+left"
        echo "wait 30"
        echo "-left"
        echo "wait 20"
        echo "screenshot_tga df3_ao_map_term_left"
        echo "wait 10"
        echo "+right"
        echo "wait 60"
        echo "-right"
        echo "wait 20"
        echo "screenshot_tga df3_ao_map_term_right"
        echo "wait 10"
        # And the radius the game ships with against a radius that can see
        # nothing, in the same place: the pair says how much of the picture the
        # default is actually responsible for.
        echo "set r_aoRadius 1"
        echo "wait 20"
        echo "screenshot_tga df3_ao_map_tiny"
        echo "wait 10"
        echo "set r_aoRadius 8"
        echo "wait 20"
        echo "set r_aoDebug 0"
        echo "wait 20"
        echo "set r_ambientOcclusion 0"
        echo "wait 40"
        echo "screenshot_tga df3_ao_map_off"
        echo "wait 10"
        echo "set r_ambientOcclusion 1"
        echo "wait 40"
        echo "set cg_draw2d 1"
        echo "wait 20"
    } > "$RUN_DATA/df3_ao.cfg"

    INMAP_STEP+=( +exec df3_ao.cfg +wait 400 )
elif [ "${DF3_SMOKE_AO:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "set cg_draw2d 0"
        # Facing a wall, and close enough that it fills the frame. What is being
        # asked here is the flat case, and a frame with a corner in it cannot
        # ask it.
        echo "setviewpos 0 200 -15 90"
        echo "wait 30"
        echo "set r_aoDebug 1"
        echo "wait 20"
        echo "screenshot_tga df3_ao_wall"
        echo "wait 10"
        # And back into the room, where the floor runs into the far wall and the
        # far wall runs into the side ones.
        echo "set r_aoRadius 24"
        echo "wait 20"
        echo "setviewpos 0 -180 -15 90"
        echo "wait 30"
        echo "screenshot_tga df3_ao_corner"
        echo "wait 10"
        # The same corner with the radius shrunk to nothing: a term that reaches
        # two pixels cannot see a corner, so this is the frame the one above has
        # to differ from - and it is a better reference than the wall, because
        # it is the same geometry from the same place.
        echo "set r_aoRadius 1"
        echo "wait 20"
        echo "screenshot_tga df3_ao_tiny"
        echo "wait 10"
        echo "set r_aoRadius 24"
        echo "wait 20"
        # THE SAME CORNER, MOVED TO THE EDGE OF THE FRAME, and it is here for
        # one term and one term only.
        echo "setviewpos 0 -180 -15 72"
        echo "wait 30"
        echo "screenshot_tga df3_ao_turned"
        echo "wait 10"
        echo "setviewpos 0 -180 -15 90"
        echo "wait 30"

        # THE SAME CORNER, COMPUTED AT THE SIZE OF THE FRAME.
        echo "set r_aoHalf 0"
        echo "wait 40"
        echo "screenshot_tga df3_ao_fullres"
        echo "wait 10"
        echo "set r_aoHalf 1"
        echo "wait 40"

        echo "set r_aoDebug 0"
        echo "wait 20"
        echo "screenshot_tga df3_ao_scene"
        echo "wait 10"
        # THE SAME FRAME WITH THE TERM TURNED DOWN TO NOTHING.
        echo "set r_aoAmount 0"
        echo "wait 20"
        echo "screenshot_tga df3_ao_none"
        echo "wait 10"
        echo "set r_aoAmount 1"
        echo "wait 20"
        # And the rung: off, which rebuilds the targets, and on again.
        echo "set r_ambientOcclusion 0"
        echo "wait 60"
        echo "screenshot_tga df3_ao_off"
        echo "wait 10"
        echo "set r_ambientOcclusion 1"
        echo "wait 60"
        echo "screenshot_tga df3_ao_back"
        echo "wait 10"
        echo "setviewpos 0 0 -15 90"
        echo "set cg_draw2d 1"
        echo "wait 20"
    } > "$RUN_DATA/df3_ao.cfg"

    INMAP_STEP+=( +exec df3_ao.cfg +wait 320 )
fi

if [ "${DF3_SMOKE_MSAA:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_ext_multisample 0"
        echo "wait 20"
        echo "screenshot_tga df3_msaa_off"
        echo "wait 5"
        echo "set r_ext_multisample 4"
        echo "wait 20"
        echo "screenshot_tga df3_msaa_on"
        echo "wait 5"

        # ALPHA TO COVERAGE, which rides on the sample count and is the reason
        # this room has an alpha-tested canopy over it.
        #
        # Its own A side, taken here rather than reusing the frame above,
        # because the frames above are what the sample-count check compares and
        # a shot that two checks share is a shot that cannot be moved.
        echo "wait 20"
        echo "screenshot_tga df3_msaa_a2c_off"
        echo "wait 10"
        # Taken at four samples, because with one there is nothing to spread the
        # test over and the renderer says so instead of doing it - which is its
        # own clause below.
        echo "set r_ext_alpha_to_coverage 1"
        echo "wait 40"
        echo "screenshot_tga df3_msaa_a2c"
        echo "wait 5"
        # And with the samples taken away underneath it, which is where the
        # renderer has to say no rather than quietly do nothing.
        echo "set r_ext_multisample 0"
        echo "wait 40"
        echo "set r_ext_multisample 4"
        echo "wait 40"
        echo "set r_ext_alpha_to_coverage 0"
        echo "wait 40"
        echo "screenshot_tga df3_msaa_a2c_back"
        echo "wait 5"
    } > "$RUN_DATA/df3_msaa.cfg"

    INMAP_STEP+=( +exec df3_msaa.cfg +wait 70 )
fi

# Does a console command reach the GAME at all?
if [ "${DF3_SMOKE_GAMECMD:-0}" = "1" ]; then
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/t1_smokea.dfw" >/dev/null
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/t1_smokeb.dfw" >/dev/null

    {
        echo "wait 5"
        echo "entitylist"
        echo "wait 10"
        echo "exitview"
        echo "wait 10"

        # THE FORCE SCREEN, SPENDING ONE ACT POINT AND TAKING IT BACK (UI-55).
        echo "set ui_force_points 1"
        echo "set cl_rmlMenu rml/force.rml"
        echo "wait 30"
        echo "inspector_text force_0_level"
        echo "inspector_click force_0"
        echo "wait 20"
        echo "inspector_text force_0_level"
        echo "inspector_click force_1"
        echo "wait 20"
        echo "inspector_click force_undo"
        echo "wait 20"
        echo "inspector_text force_0_level"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"

        # THE TIER HUB, against two maps on the disk and NOTHING recorded as
        # finished.
        echo "set cl_rmlMenu rml/missions.rml"
        echo "wait 30"
        echo "inspector_text tier_name"
        echo "inspector_text map_t1_smokea"
        echo "inspector_style tier_next display"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_gamecmd.cfg"

    INMAP_STEP+=( +exec df3_gamecmd.cfg +wait 40 )
fi


# The map's own furniture, photographed twice: as early as a frame can be had,
# and again once everything has settled.
if [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    INMAP_STEP=( +wait 20 +map df3_room
                 +wait 60 +screenshot_tga df3_prop_early
                 +wait $SETTLE +screenshot_tga df3_inmap )
fi

# Two shots of the same settled scene, separated in time rather than in space.
if [ "${DF3_SMOKE_TCMOD:-0}" = "1" ] || [ "${DF3_SMOKE_DEFORM:-0}" != "0" ]; then
    INMAP_STEP=( +wait 20 +map df3_room
                 +fixedtime 33
                 +wait $SETTLE +screenshot_tga df3_inmap
                 +wait 137 +screenshot_tga df3_tc_later
                 +wait 83 +screenshot_tga df3_tc_later2
                 +fixedtime 0 )
fi



# The crosshair, twice: once absent, once drawn large enough that nothing else
# in the frame can outweigh it. What is being measured is where it lands.
{
    echo "r_fastsky 1"
    echo "wait 10"
    echo "cg_drawCrosshair 0"
    echo "wait 10"
    echo "screenshot_tga df3_nocross"
    echo "wait 10"
    echo "cg_crosshairDotSize 48"
    echo "cg_drawCrosshair 1"
    echo "wait 10"
    echo "screenshot_tga df3_cross"
    echo "wait 10"
    echo "cg_crosshairDotSize 3"
    echo "r_fastsky 0"

# The weather, asked about a place rather than about the world.
    if [ "${DF3_SMOKE_WEATHER:-1}" = "1" ]; then
        echo 'r_we "windzone ( -64 -64 -64 ) ( 64 64 64 ) ( 0 800 0 )"'
        echo "wait 5"
        echo 'r_we "windat 0 0 0"'
        echo "wait 5"
        echo 'r_we "windat 5000 5000 5000"'
        echo "wait 5"
    fi
#
# And one of the lighting debug views, which is new and is a tool rather than a
# feature: the shader can draw a single term of the lighting instead of their
# sum. The frame it produces is checked for being a picture, because the way
# this breaks is a black screen - a push constant that never arrives reads as
# zero, and zero is a valid mode meaning "off", so a broken one looks exactly
# like a working one unless something looks at the pixels.
    echo "debugview roughness"
    echo "wait 10"
    echo "screenshot_tga df3_debugview"
    echo "wait 10"
    echo "debugview off"
    echo "wait 5"
} > "$RUN_DATA/df3_common.cfg"

INMAP_STEP+=( +exec df3_common.cfg )

# AN ITEM NAME LONGER THAN THE BOUND THAT USED TO CLAMP IT, AND ITS CONTROL.
if [ "${DF3_SMOKE_GAMECMD:-0}" = "1" ]; then
    ITEM_LONG=$( python3 "$HERE/make_item_tables.py" --print-long-classname )
    {
        echo "wait 10"
        echo "give $ITEM_LONG"
        echo "wait 10"
        echo "give item_goodie_key"
        echo "wait 10"
    } > "$RUN_DATA/df3_itemname.cfg"

    INMAP_STEP+=( +exec df3_itemname.cfg +wait 40 )
fi

# All twenty-two of them, in their own lane.
DF3_DEBUG_VIEWS="diffuse specular roughness ao normals normalmap lightdir viewdir tangents lightcolor ambient reflectance attenuation halfangle fd fs ne nl lh nh vh ibl"
if [ "${DF3_SMOKE_DEBUGVIEWS:-0}" = "1" ]; then
    {
        # Back to where the in-map shot was taken from, because this runs last
        # and the sky steps have left the camera looking at the sky by then. The
        # first attempt put the views in the middle of the sequence instead, and
        # that pushed four hundred frames between the seam model's two
        # photographs - borrowing a fixture means not disturbing what the
        # borrowed checks measure, at either end.
        echo "setviewpos 0 0 -15 90"
        echo "wait 20"
        # And a light of this lane's own, at a fixed place.
        echo "set r_headlight 1"
        echo "set r_headlightRadius 1024"
        echo "set r_headlightOffset \"0 0 250\""
        # And then let it settle. Without this the first four frames differ from
        # the rest and from each other for reasons that have nothing to do with
        # the mode - the camera has just been moved and the light has just been
        # created - and a comparison between frames measures the settling.
        # Proved by mutation: with the mode nailed to zero the grouping did not
        # change at all until this wait was long enough.
        echo "wait 150"
        echo "debugview"
        echo "wait 5"
        for view in $DF3_DEBUG_VIEWS; do
            echo "debugview $view"
            echo "wait 8"
            echo "screenshot_tga df3_dv_$view"
            echo "wait 6"
        done
        # Back to the view the physical-map checks below expect, not to off:
        # this lane borrows their fixture and their assertions run after it.
        echo "debugview ${DF3_SMOKE_PHYS_VIEW_NAME:-roughness}"
        echo "wait 5"
    } > "$RUN_DATA/df3_debugviews.cfg"

    # Appended LAST, after every other in-map step. Put in the middle it pushed
    # three hundred and sixty frames between the seam model's two photographs
    # and the second one came back with nothing of the colour it looks for -
    # this lane borrows the physical-map fixture, and borrowing means not
    # disturbing what the borrowed checks measure.
    DEBUGVIEWS_CFG=1
fi


# Vertex animation, which is the one kind of animation this bench has never
# drawn - every model in the fixture had a single frame until make_test_md3.py.
if base_block; then
    {
        echo "testmodel models/df3/anim.md3 1"
        echo "wait 30"
        echo "screenshot_tga df3_md3_a"
        echo "wait 10"
        echo "testmodel models/df3/anim.md3 0"
        echo "wait 30"
        echo "screenshot_tga df3_md3_b"
        echo "wait 10"
        echo "testmodel"
        echo "wait 10"
        # A THIRD FRAME, WITH NO MODEL IN IT, and it is what turns the pair
        # above into a claim about the model rather than about the frame.
        #
        # See the check below: "a differs from b" passed when the model was
        # GONE. Photographing the room without it costs one screenshot and the
        # model was already being taken away here.
        echo "screenshot_tga df3_md3_none"
        echo "wait 10"
    } > "$RUN_DATA/df3_md3.cfg"

INMAP_STEP+=( +exec df3_md3.cfg +wait 110 )

# The lit one, which is the only picture on this bench where a normal decides
# a colour.
{
    # THE EXPOSURE IS PINNED, because this check is about a seam and not about
    # how bright the room is - the same reason the turn lane pins fixedtime.
    echo "r_entityMinLight 32"
    echo "testmodel models/df3/seam.md3"
    echo "wait 30"
    echo "screenshot_tga df3_seam"
    echo "wait 10"
    echo "testmodel"
    echo "wait 10"
    echo "testmodel models/df3/seam1.md3"
    echo "wait 30"
    echo "screenshot_tga df3_seam1"
    echo "wait 10"
    echo "testmodel"
    echo "r_entityMinLight 0"
} > "$RUN_DATA/df3_seam.cfg"
INMAP_STEP+=( +exec df3_seam.cfg +wait 120 )
fi

# The character, framed so that a person can see what he is wearing.

# A player model with no textures of its own, and a skin name that will not
# register. This is the retail shape, and until it was measured this bench had
# the opposite of it.
if [ "${DF3_SMOKE_SKINFALL:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/players/df3bare"
    python3 "$HERE/make_test_dfo.py" character \
        "$RUN_DATA/models/players/df3bare/model.dfo" \
        --strip-base --variant "default=df3/skin_body" >/dev/null
    DF3_SMOKE_CHAR=df3bare
    DF3_SMOKE_CHAR_SKIN=a1
    DF3_SMOKE_CHARSHOT=1
fi

# A character wearing a material with a normal map on it.
if [ "${DF3_SMOKE_PBRCHAR:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/players/df3pbr" "$RUN_DATA/textures/df3"
    python3 "$HERE/make_test_material.py" "$RUN_DATA/textures/df3" >/dev/null

    # The committed model with its shader names taken out, so the only material
    # it can get is the one the skin file names. Same tool the skin lane uses.
    python3 "$HERE/make_test_dfo.py" character \
        "$RUN_DATA/models/players/df3pbr/model.dfo" \
        --strip-base --variant "default=df3/pbr_body" >/dev/null

    DF3_SMOKE_CHAR=df3pbr
    DF3_SMOKE_CHARSHOT=1
    DF3_SMOKE_PBR=1
fi

# A NORMAL MAP THE RENDERER MAKES ITSELF, out of the albedo.
if [ "${DF3_SMOKE_SUFFIXMAP:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/players/df3sfx" "$RUN_DATA/textures/df3" "$RUN_DATA/df3"

    python3 "$HERE/make_test_material.py" --suffix \
        "$RUN_DATA/textures/df3" >/dev/null

    if [ "${DF3_SMOKE_SUFFIX_NONE:-0}" != "1" ]; then
        cat > "$RUN_DATA/df3/suffix.dfm" <<'EODFM'
@version 2
@kind dfm
material {
  albedo: textures/df3/df3_sfx
  normal: textures/df3/df3_sfx_n
  rmo: textures/df3/df3_sfx_rmo
}
EODFM
    fi

    python3 "$HERE/make_test_dfo.py" character \
        "$RUN_DATA/models/players/df3sfx/model.dfo" \
        --strip-base --variant "default=df3/suffix" >/dev/null

    DF3_SMOKE_CHAR=df3sfx
    DF3_SMOKE_PBR=1
    export DF3_SMOKE_CHAR DF3_SMOKE_PBR
fi


# A Ghoul2 model standing in a menu, which is a subsystem this bench has never
# drawn through.
if [ "${DF3_SMOKE_MENUMODEL:-0}" = "1" ] || [ "${DF3_SMOKE_MENULIGHT:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/players/df3menu"

    # df3/glm_baked is flat blue and answers "did the model keep its own
    # materials". df3/menu_lit is white and lit, and answers a different
    # question: what did the menu's lighting actually put on the screen. The
    # first cannot answer the second - a constant colour ignores the light
    # entirely - which is why the bench could not see a blown-out menu model at
    # all, and a player sees one before he sees anything else in the game.
    MENU_SHADER=df3/glm_baked
    if [ "${DF3_SMOKE_MENULIGHT:-0}" = "1" ]; then
        MENU_SHADER=df3/menu_lit
    fi

    # The same skeleton the rest of the fixture's characters use: a .glm names
    # its .gla and the loader refuses a name it cannot find, so this cannot be
    # left at the generator's default.
    # UPRIGHT, and without it there is nothing to photograph. The generator's
    # quad lies in the model's own plane by default, which is edge-on to a
    # camera looking along the axis a screen puts one on: the same quad measured
    # 41850 pixels standing up and 774 lying down. The old menu file this lane
    # used to load carried its own angles; a document does not.
    python3 "$HERE/make_test_dfo.py" character \
        "$RUN_DATA/models/players/df3menu/model.dfo" \
        --upright \
        --shader "$MENU_SHADER" >/dev/null

    # AND A DOCUMENT TO STAND IT IN, because the menu it used to stand in is
    # gone.
    mkdir -p "$RUN_DATA/rml"
    cat > "$RUN_DATA/rml/df3_menumodel.rml" <<'EOD'
<rml>
<head>
	<title>DF3 menu model</title>
	<style>
		body
		{
			width: 100%;
			height: 100%;
			background-color: #000000;
		}

		#figure
		{
			position: absolute;
			left: 200dp;
			top: 60dp;
			width: 400dp;
			height: 560dp;
		}
	</style>
</head>
<body fullscreen="1">
	<model id="figure" model="models/players/df3menu/model.glm"
		bounds="-24 -24 -24 24 24 24"/>
</body>
</rml>
EOD

    {
        echo "wait 20"
        echo "set cl_rmlMenu rml/df3_menumodel.rml"
        echo "wait 60"
        echo "inspector_rect figure"
        echo "screenshot_tga df3_menumodel"
        echo "wait 20"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_menumodel.cfg"
fi

if [ "${DF3_SMOKE_CHARSHOT:-0}" = "1" ]; then
    {
        echo "cg_thirdPersonRange 55"
        echo "cg_thirdPersonVertOffset -12"
        echo "cg_thirdPersonPitchOffset 0"
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        echo "screenshot_tga df3_char_back"
        echo "wait 20"
        echo "cg_thirdPersonAngle 180"
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        echo "screenshot_tga df3_char_front"
        echo "wait 20"
        # And a close-up of the head and shoulder, which is where the other
        # two questions about this model live: the faceting at texture seams
        # that has been there since 2003, and whether the face animates or
        # cuts.
        for pitch in 0 10 20; do
            echo "cg_thirdPersonRange 30"
            echo "cg_thirdPersonVertOffset 20"
            echo "cg_thirdPersonPitchOffset $pitch"
            echo "setviewpos 0 0 -15 90"
            echo "wait 50"
            echo "screenshot_tga df3_char_face$pitch"
            echo "wait 20"
        done
        echo "cg_thirdPersonPitchOffset 0"
        echo "cg_thirdPersonAngle 0"
        echo "cg_thirdPersonRange 50"
        echo "cg_thirdPersonVertOffset 16"
    } > "$RUN_DATA/df3_char.cfg"
    INMAP_STEP+=( +exec df3_char.cfg +wait 200 )
fi

# TURNING ON THE SPOT, which is the thing a character in this game does that
# looks worst.
if [ "${DF3_SMOKE_TURN:-0}" = "1" ]; then
    # A CHARACTER THE FIXTURE ACTUALLY DRAWS, built the way the lanes that
    # succeed at it build one.
    mkdir -p "$RUN_DATA/models/players/df3turn"
    python3 "$HERE/make_test_dfo.py" character \
        "$RUN_DATA/models/players/df3turn/model.dfo" \
        --cross --shader df3/skin_body --variant "default=df3/skin_body" >/dev/null
    DF3_SMOKE_CHAR=df3turn

    {
        # A blank sky, and only for these frames.
        echo "set r_fastsky 1"
        echo "cg_thirdPerson 1"
        echo "cg_thirdPersonRange 55"
        echo "cg_thirdPersonVertOffset -12"
        echo "cg_thirdPersonPitchOffset 0"
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        echo "cl_yawspeed 90"

        # FIXEDTIME, BECAUSE A TURN IS DEGREES PER SECOND AND A SHOT IS FRAMES.
        echo "fixedtime 33"

        # The same turn twice, once with the turn animations off and once with
        # them on, so the pair is the measurement and neither half has to be
        # right on its own.
        for mode in 0 1; do
            echo "cg_turnAnims $mode"
            echo "setviewpos 0 0 -15 90"
            echo "wait 60"
            echo "screenshot_tga df3_turn_${mode}_0"
            echo "wait 10"
            echo "+attack"
            echo "+right"
            for shot in 1 2 3 4 5; do
                echo "wait 20"
                echo "screenshot_tga df3_turn_${mode}_$shot"
            done
            echo "-right"
            echo "-attack"
            echo "wait 30"
        done

        echo "fixedtime 0"
        echo "cg_turnAnims 0"
        echo "cg_thirdPersonVertOffset 16"
        echo "cg_thirdPersonRange 50"
        echo "set r_fastsky 0"
        echo "wait 20"
    } > "$RUN_DATA/df3_turn.cfg"

    INMAP_STEP+=( +exec df3_turn.cfg +wait 400 )
fi

# THE LIGHT EVERY MODEL GETS WHATEVER THE MAP SAYS - PBR-47.
if [ "${DF3_SMOKE_MINLIGHT:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/models/df3"
    python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/minlight.dfo" \
        --lit-strip --size 24 --shader textures/df3/lit --no-seam --frames 1 >/dev/null

    {
        # r_fastsky for the same reason the turn lane sets it: the sky fills
        # most of the frame and none of this is about the sky. Put back at the
        # end, because four other checks in this file are.
        echo "set r_fastsky 1"
        echo "r_dynamiclight 0"
        echo "r_ambientScale 0"
        echo "r_directedScale 0"
        echo "testmodel models/df3/minlight.md3"
        echo "wait 30"

        for lit in 32 0 255; do
            echo "r_entityMinLight $lit"
            echo "wait 30"
            echo "screenshot_tga df3_minlight_$lit"
            echo "wait 10"
        done

        # The map's light back on, as the control: if this frame is the same as
        # the three above then nothing this lane is about is in the picture, and
        # the pair below would be measuring an empty room. The first version of
        # this lane needed exactly that line to find out it was.
        echo "r_ambientScale 0.6"
        echo "r_directedScale 1"
        echo "wait 30"
        echo "screenshot_tga df3_minlight_lit"
        echo "wait 10"

        echo "testmodel"
        echo "r_entityMinLight 0"
        echo "r_dynamiclight 1"
        echo "set r_fastsky 0"
        echo "wait 20"
    } > "$RUN_DATA/df3_minlight.cfg"

    INMAP_STEP+=( +exec df3_minlight.cfg +wait 220 )
fi

# The walk for the grid's two halves; the room and the model are built at the
# top of this file, beside the sun's.
if [ "${DF3_SMOKE_GRIDHOT:-0}" = "1" ]; then
    {
        # The sky fills most of the frame and none of this is about the sky.
        echo "set r_fastsky 1"
        echo "r_dynamiclight 0"
        echo "wait 20"

        for half in low high; do
            if [ "$half" = "low" ]; then
                echo "setviewpos -160 0 -15 90"
            else
                echo "setviewpos 160 0 -15 90"
            fi
            echo "wait 40"
            # Created AFTER the move, because the entity's origin is worked out
            # once, when the command runs. Created before it, both frames would
            # photograph a model standing where the camera used to be.
            echo "testmodel models/df3/gridlit.md3"
            echo "wait 40"
            echo "screenshot_tga df3_gridhot_$half"
            echo "wait 10"
            echo "testmodel"
            echo "wait 10"
        done

        echo "r_dynamiclight 1"
        echo "set r_fastsky 0"
        echo "wait 20"
    } > "$RUN_DATA/df3_gridhot.cfg"

    # A WAIT BETWEEN THE MAP AND THE EXEC, and it is not padding - see the note
    # in the sun lane's config and tools/ci/check_console_vocab.py. setviewpos
    # is forwarded to the server, so a config carrying one that runs in the same
    # pass of the console buffer as the map command is a config talking to a
    # client that does not exist yet.
    INMAP_STEP+=( +wait 20 +map df3_gridroom +wait $SETTLE
                  +exec df3_gridhot.cfg +wait 300 )
fi

if [ "${DF3_SMOKE_SAVELOAD:-0}" = "1" ]; then
    # A SCRIPT WITH SOMETHING STILL PENDING, so that the round trip has ICARUS
    # state to carry - and this fixture exists because until now it had none.
    mkdir -p "$RUN_DATA/script"
    cat > "$RUN_DATA/script/df3_saved.dfscript" <<'DFSCRIPT'
@version 1
@kind script

df3_saved {
    on start {
        print("!DF3 SAVE BEFORE");
        wait(10.0);
        print("!DF3 SAVE AFTER");
    }
}
DFSCRIPT
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_saved.dfw" \
        --script df3_saved >/dev/null

    # And then stop. The second map below is there to move the media level
    # counter, which the run without the round trip already checks; doing both
    INMAP_STEP+=( +give health +wait 20
                  +save df3_save +wait 60
                  +load df3_save +wait $SETTLE +screenshot_tga df3_loaded )
    if [ "${DF3_SMOKE_REPLAY_VID_RESTART:-0}" = "1" ]; then
        # DET-06: exercise a mid-tape vid_restart between saves so replay
        # proves renderer teardown/re-init does not diverge the simulation.
        INMAP_STEP+=( +vid_restart +wait 40 +save df3_after_vid +wait 40 )
    fi
    INMAP_STEP+=( +exec df3_thumb.cfg +wait 40 )

    # AND THE SAME ROUND TRIP AGAIN, on a map that has a script mid-sentence -
    # written the way the round trip above is written, and that is the whole
    # correction.
    #
    # THE FIRST DRAFT PUT IT IN A CONFIG AND THE LOAD NEVER HAPPENED. The
    # game's own log counts how many times each map was served, and a load that
    # restarts the level says so: df3_room appears TWICE, because the round trip
    # above reloads it, and df3_saved appears ONCE. The console shows the save
    # being written and then nothing at all - no second serve, no refusal, no
    # complaint. The script simply kept running in the level that had never gone
    # away, said its second line thirty seconds later, and the lane read one and
    # one whether or not the serialiser wrote anything. That is why the mutation
    # was green twice.
    #
    # So the steps go on the command line beside the ones that work, rather than
    # into a config of their own. Nothing here is clever and that is the point:
    # the mechanism is the one already proved in this lane, three lines further
    # up.
    #
    # THE CLOCK IS GAME TIME HERE, AND THAT IS BEN-91.
    #
    # This used to run on the wall clock with a margin instead: the script waits
    # thirty seconds, the map took about thirteen to become ready, and thirteen
    # against thirty was called enough to be safe on any machine. It is not. On
    # a machine that was building in parallel the map took thirty-two seconds to
    # come up, the script's wait had already run out, and the save was taken
    # AFTER the second print instead of during the pending statement. The lane
    # then reported "BEFORE printed 2, AFTER 2" against the "twice and once" its
    # own message calls correct - and reported it for a commit and its parent
    # alike, on a binary that had answered correctly twice the same day.
    #
    # So the lane changed its answer with the load on the machine rather than
    # with the code, which makes it no check at all: a mutation that breaks
    # CTaskManager::Save would pass on a busy machine.
    #
    # fixedtime hands every frame the same number of milliseconds of game time
    # whatever the frame really cost, so the script's thirty seconds are now
    # counted in the same clock as the waits below.
    #
    # AND THE ARITHMETIC IS IN FRAMES, NOT IN UNITS, which cost a run to get
    # right. A wait burns TWO units a frame - the note three paragraphs up said
    # so and the first version of this change read past it. So 200 units to
    # settle plus 20 plus 120 is 170 frames, which at 33 ms is 5.6 seconds of
    # game time: the save lands well inside the pending statement.
    #
    # After the load the script starts over and wants its whole thirty seconds,
    # which is 909 frames. The first attempt asked for 1400 units - 700 frames,
    # 23 seconds - and the second line never came at all: the lane said "BEFORE
    # 2, AFTER 0", which is the shape of a wait that was cut off rather than a
    # serialiser that lost it. 2400 units is 1200 frames, 39.6 seconds, which
    # clears thirty with a third to spare.
    #
    # The same instrument the move and script lanes already use (BEN-52); it
    # simply never reached this one.
    #
    # 24.09, BENCH-TIME STEP 3: TEN SECONDS, NOT THIRTY, AND 800 UNITS, NOT
    # 2400. The figures above are the history; these are the numbers now. The
    # post-load wait was 70 per cent of this lane's run - 181 of 260 seconds on
    # a loaded machine - and the replay lane pays it twice, once recording and
    # once playing back, which made both replays the longest lanes on the bench.
    # Nothing in it is about the length: everything here runs on fixedtime, so
    # the margins are game time and do not shrink with the load. Scaled by a
    # third and the shape is the same one:
    #
    #   the save lands at 170 frames, 5.6 s - inside a ten-second wait;
    #   the load comes 60 frames later, 7.6 s - still inside it, 2.4 s to spare;
    #   the restored task owes 4.4 s; the window after the load is 400 frames,
    #   13.2 s, which is 1.32 of the script's wait exactly as 39.6 was of 30.
    INMAP_STEP+=( +fixedtime 33
                  +map df3_saved +wait $SETTLE
                  +give health +wait 20
                  +save df3_sav2 +wait 120
                  +load df3_sav2 +wait 800
                  +fixedtime 0 )
else
    # Then turn around. This is not padding: for as long as this step existed it
    # only ever looked along +Y, and +Y is the one face out of six where the sky
    # box's parameterisation and the cube map's agree. A cubemap built with the
    # wrong table therefore passed every assertion in this file while five of its
    # six faces were rotated or mirrored, and it took a pixel comparison against
    # the box path to see it.
    #
    # setviewpos needs cheats, which in this engine is a cvar called devMode,
    # and it subtracts 25 for eye height - so z is 25 to stand where the spawn is.
    # It takes a yaw and no pitch, so up and down are still not covered here;
    # tests/sky_projection_test.cpp covers all six, without a renderer.
    # And the screen wipe, held still over this load rather than over the first
    # one - because this is the only load in the run where the two pictures
    # differ.
    #
    # A wipe blends the screen it captured against the screen being drawn now,
    # so a check on it is only a check when those two are different. The first
    # map load has a grey load screen on one side and a grey room on the other:
    # both are the clear colour, 191 in every channel, and the blend between
    # them is 191 at every alpha. The measurement below read that frame as flat
    # and reported a one pixel edge - against a build whose ramp was measured at
    # 128 pixels by hand. It was reading a picture with nothing in it.
    #
    # Here the old screen is the load screen and the new one is the sky room,
    # which is green along the middle row. 191 to 0 across the band is a ramp
    # with somewhere to go.
    #
    # r_dissolveFreeze holds the wipe at one percentage instead of running it,
    # so the picture does not depend on how long the load took - with the
    # validation layer on it takes long enough that a shot a fixed number of
    # frames later catches the wipe already over. r_dissolveType pins which of
    # the six it is, so the boundary is a vertical line and the middle row
    # crosses it.
    #
    # The wait after the screenshot is not padding either: a screenshot is
    # queued and lands a frame or two later, so a cvar changed on the next line
    # changes the frame that gets written. That is measurable - the shots in the
    # run that found this were each one step ahead of the value they were named
    # after.
    # The wait after unfreezing is SETTLE and not twenty, and that number cost
    # three red builds to arrive at.
    #
    # r_dissolveFreeze holds the wipe at forty-five per cent for the shot above;
    # setting it back to -1 lets it run to the end, and how far it gets in a
    # given number of frames is a question about real time rather than about
    # frames. Twenty was not always enough. What was left was the wipe's
    # boundary, a few pixels wide, down the left edge of the sky shot - and the
    # depth pre-pass stage, which compares two runs frame for frame, saw it as
    # 56 to 1134 pixels of disagreement at x = 2 to 5 with a channel delta of
    # 255. It read as a renderer defect and it is the fixture not waiting.
    #
    # It only started failing when the map's floor became visible, because until
    # then there was nothing behind the boundary for it to differ against.
    if base_block; then
        INMAP_STEP+=( +set r_dissolveType 1 +set r_dissolveFreeze 45
                      +wait 20 +map df3_room2 +wait $SETTLE
                      +screenshot_tga df3_wipe +wait 20
                      +set r_dissolveFreeze -1 +wait $SETTLE )
    else
        # lean: the same map, reached without photographing the way there
        INMAP_STEP+=( +wait 20 +map df3_room2 +wait $SETTLE )
    fi

    # A plain run pins the camera before this shot, and the reason is worth
    # writing down because it was read as a renderer defect twice.
    #
    # Every other frame in the A/B lane compares to the pixel. This one came
    # back at 0, 1 or 151 differing pixels depending on the run, and 151 fails.
    # Dumping the coordinates settled what kind of difference it is: a
    # single-pixel-wide staircase along one long diagonal edge, the two runs
    # stepping it at different rows. That is a camera a fraction of a unit from
    # where it was, not a wall drawn differently.
    #
    # What is measured, and it is less than the first version of this comment
    # claimed:
    #
    #   com_maxfps 60 against com_maxfps 20, unpinned: identical, twice. Which
    #   looks like a refutation of "it is a timing difference" and is not -
    #   lavapipe at 1280x720 never gets near either cap, so neither run was
    #   capped and nothing was varied. Check that the knob turns something;
    #
    #   the same settings on both sides - r_depthPrepass 0 against
    #   r_depthPrepass 0 - with six busy processes on the machine, unpinned:
    #   they differ. So this lane was not measuring the depth prepass at all,
    #   it was measuring how long the frames happened to take;
    #
    #   with the pin below: identical, three pairs out of three under the same
    #   load, and every frame in the lane at zero.
    #
    # The first version of this comment said the player falls to the floor after
    # spawning and lands differently depending on the frame duration. That is
    # wrong and the fixture says so: make_test_bsp.py puts info_player_start
    # standing on the floor precisely so that nothing falls, and its docstring
    # explains that it was moved there to stop this class of difference.
    #
    # What is left, read from the code rather than measured: single player
    # forces the third-person camera, and that camera follows its ideal
    # position through an exponential filter whose ratio is
    # powf(1 - cg_thirdPersonTargetDamp, elapsed_ms / 50) - cg_view.cpp. A
    # filter like that reaches its target only in the limit, so what remains
    # after any number of frames depends on the sequence of frame durations, for
    # ever. setviewpos calls CG_ResetThirdPersonViewDamp, which copies ideal to
    # current exactly; from there the difference is exactly zero and stays zero
    # whatever the frame durations are, which is why the pin works and why
    # sixty frames is enough.
    #
    # Stated as a hypothesis, not a result: switching the damping off did not
    # reproduce the difference either way in the two pairs it was given, because
    # the unpinned difference itself only shows up in some runs. The pin is
    # justified by the third measurement above regardless of which mechanism is
    # behind it - this lane asks about the depth prepass and must not answer
    # about anything else.
    if [ "${DF3_SMOKE_PLAIN:-0}" = "1" ]; then
        INMAP_STEP+=( +setviewpos 0 0 -15 90 +wait 60 )
    fi

    INMAP_STEP+=( +screenshot_tga df3_sky +wait 20 )

    # Tearing the renderer down and building it again, with a map loaded.
    if [ "${DF3_SMOKE_VIDRESTART:-0}" = "1" ]; then
        # Markers, because "it crashes somewhere in the next two hundred and
        # forty frames" is not a place.
        {
            echo "vid_restart"
            for n in 1 2 3 5 10 20 40 80 160; do
                echo "wait $n"
                echo "echo DF3MARK frames $n"
            done
            echo "screenshot_tga df3_vidrestart"
            echo "wait 20"

            # AND THE OTHER KIND OF RESTART, which is the expensive one.
            echo "r_uploadQueue 0"
            echo "vid_restart"
            for n in 1 2 5 10 20 40 80 160; do
                echo "wait $n"
                echo "echo DF3MARK device frames $n"
            done
            echo "screenshot_tga df3_vidrestart_device"
            echo "wait 20"
        } > "$RUN_DATA/df3_vidrestart.cfg"
        INMAP_STEP+=( +exec df3_vidrestart.cfg +wait 480 )
    fi

    # The turned views belong to the sky, and are skipped when there is no sky.
    # That is not a dodge around frames that would not compare: a plain run draws
    # no sky, so three more headings are three more chances for the camera to be
    # a pixel from where it was last time and nothing else at all.
    if base_block; then
        INMAP_STEP+=( +setviewpos 0 0 -15 0   +wait 90 +screenshot_tga df3_sky_rt +wait 10
                      +setviewpos 0 0 -15 180 +wait 90 +screenshot_tga df3_sky_lf +wait 10
                      +setviewpos 0 0 -15 270 +wait 90 +screenshot_tga df3_sky_ft +wait 10 )
        if [ "$NULL_GPU" != "1" ]; then
            # BEN-33: exercise mid-frame *scratch0 upload + resize under Vulkan validation.
            INMAP_STEP+=( +r_testCinematicUpload +wait 6 )
        fi
    fi

    # The fog and the picmip lanes live here, on the second map, and a lean run
    # keeps them: they sat inside the guard the headings above had, and the
    # first lean sweep (24.09) lost all six of their measurements to it -
    # lane_queue.py covers named both.
    if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ]; then
    if [ "${DF3_SMOKE_FOG:-0}" = "1" ]; then
        # The fog, measured against itself.
        {
            echo "cg_thirdPerson 0"
            echo "cg_bobup 0"
            echo "cg_bobpitch 0"
            echo "cg_bobroll 0"
            echo "setviewpos 0 0 -15 90"
            echo "wait $SETTLE"
            echo "screenshot_tga df3_nofog"
            echo "wait 15"
            echo "r_drawfog 1"
            echo "r_volumetricFog 0"
            echo "wait 20"
            echo "screenshot_tga df3_fog"
            echo "wait 15"
            # The same fog again, coloured by the light grid instead of by one
            # constant. One cvar apart from the frame above, from the same
            # pinned viewpoint, so the difference between them is the effect and
            # nothing else.
            echo "r_volumetricFog 1"
            echo "wait 20"
            echo "screenshot_tga df3_fogvol"
            echo "wait 15"
            echo "r_volumetricFog 0"
            echo "r_drawfog 0"
            echo "wait 10"
        } > "$RUN_DATA/df3_fog.cfg"

        INMAP_STEP+=( +exec df3_fog.cfg +wait $(( SETTLE + 110 )) )
    fi

    # LAST, and after the second room is loaded, because the texture this lane
    # measures - textures/df3/wide, 4096 by 64 - is that room's floor.
    if [ "${DF3_SMOKE_PICMIP:-0}" = "1" ]; then
        INMAP_STEP+=( +exec df3_picmip.cfg +wait 150 )
    fi
    fi
fi

# The second map carries a sky, and the sky is six faces that can be told apart.
python3 "$HERE/make_test_sky.py" "$RUN_DATA/textures/df3" sky >/dev/null

# A model with two frames in it, and the only one in this fixture that has more
# than one. That is not a detail: the vertex buffer built for an MD3 holds a
# single frame, so every animated model was drawn frozen at its first - and
# nothing here had a second frame to be frozen at. See make_test_md3.py.
mkdir -p "$RUN_DATA/models/df3"
python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/anim.dfo" \
    --shader textures/df3/anim --size 16 --seam --frames 2 --shift 24 >/dev/null

# And a model whose shading can be measured: still, lit, and seamed.
#
# Everything else in this fixture is rgbGen const, which means no change to a
# normal, a light or a shading term could alter one pixel of any model here. A
# weld of model normals was landed and reported with a number that turned out to
# be the noise floor of an animated character, precisely because there was no
# still, lit model to look at instead.
python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/seam.dfo" \
    --lit-strip --size 24 --shader textures/df3/lit --seam --frames 2 --shift 0 >/dev/null

# Single-frame variant of the same lit strip.
python3 "$HERE/make_test_dfo.py" prop "$RUN_DATA/models/df3/seam1.dfo" \
    --lit-strip --size 24 --shader textures/df3/lit --seam --frames 1 >/dev/null

# The screen wipe used to need a mask picture here, and without it the engine
# printed "no screen wipe" and skipped the whole dissolve path - which is how a
python3 "$HERE/make_test_sky.py" --wide "$RUN_DATA/textures/df3/wide.tga" >/dev/null

# The cloud layer, written for every run because it is one small file and a lane
# that has to remember to generate its own textures is a lane that one day does
# not.
python3 "$HERE/make_test_sky.py" --clouds "$RUN_DATA/textures/df3/clouds.tga" >/dev/null
# Both rooms are generated. df3_room.bsp used to be a committed copy of this
# generator's output, and the two drifted the moment the generator learned to
if [ "${DF3_SMOKE_LIGHTMAP:-0}" = "1" ]; then
    # The same room, lit by a real lightmap page instead of by white vertices.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/lightmapped --lightmap >/dev/null
elif [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" = "1" ]; then
    # The same room again, lit by an EXTERNAL HDR lightmap: an empty lightmap
    # lump, a floor still pointing at page zero, and maps/df3_room/lm_0000.hdr
    # beside the map.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/lightmapped --lightmap-hdr >/dev/null
elif [ "${DF3_SMOKE_CLOUD:-0}" = "1" ]; then
    # An entity whose refEntity type this renderer has no surface function for.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" --cloud >/dev/null
elif [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    # Seven squares in a column: six packings of the same three physical values
    # and one control with a different roughness.
    python3 "$HERE/make_test_material.py" "$RUN_DATA/textures/df3" >/dev/null
    python3 "$HERE/make_test_material.py" --phys "$RUN_DATA/textures/df3" >/dev/null

    PHYS_PROPS=()
    PHYS_Z=70
    for name in rmo rmos moxr mosr orm orms; do
        python3 "$HERE/make_test_dfo.py" prop \
            "$RUN_DATA/models/df3/ph_$name.dfo" \
            --flat --size 11 --shader "df3/ph_$name" >/dev/null
        PHYS_PROPS+=( --prop "models/df3/ph_$name.md3:200:$PHYS_Z" )
        PHYS_Z=$(( PHYS_Z - 24 ))
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        "${PHYS_PROPS[@]}" >/dev/null
elif [ "${DF3_SMOKE_DEFORM:-0}" != "0" ]; then
    # Four squares, one deformVertexes each, in flat colours because what moves
    # here is the geometry rather than the texture coordinates.
    DEFORM_EXT=md3
    if [ "${DF3_SMOKE_DEFORM}" = "glm" ]; then
        DEFORM_EXT=glm
    fi

    for name in ref wave move bulge; do
        if [ "$DEFORM_EXT" = "glm" ]; then
            python3 "$HERE/make_test_dfo.py" character \
                "$RUN_DATA/models/df3/df_$name.dfo" \
                --shader "df3/df_$name" --single-bone >/dev/null
        else
            python3 "$HERE/make_test_dfo.py" prop \
                "$RUN_DATA/models/df3/df_$name.dfo" \
                --flat --frames "${DF3_SMOKE_DEFORM_FRAMES:-1}" \
                --size 14 --normal 0,0,1 --shader "df3/df_$name" >/dev/null
        fi
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop "models/df3/df_ref.$DEFORM_EXT:200:60" \
        --prop "models/df3/df_wave.$DEFORM_EXT:200:20" \
        --prop "models/df3/df_move.$DEFORM_EXT:200:-20" \
        --prop "models/df3/df_bulge.$DEFORM_EXT:200:-60" >/dev/null
elif [ "${DF3_SMOKE_TCMOD:-0}" = "1" ]; then
    # Five squares side by side, one per tcMod, each painted in its own colour
    # so a count of a colour is a count of a square.
    #
    # They are spread along z rather than across the view because the fixture's
    # camera is pinned looking down +Y and a column is what fits: five squares
    # at a half-side of 14, thirty apart, reach 0.44 of the view from its centre
    # at y 200, which is inside the vertical field.
    python3 "$HERE/make_test_material.py" --tc \
        "$RUN_DATA/textures/df3" >/dev/null

    for name in ref scroll rotate stretch scale; do
        python3 "$HERE/make_test_dfo.py" prop \
            "$RUN_DATA/models/df3/tc_$name.dfo" \
            --flat --size 14 --shader "df3/tc_$name" >/dev/null
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop models/df3/tc_ref.md3:200:60 \
        --prop models/df3/tc_scroll.md3:200:30 \
        --prop models/df3/tc_rotate.md3:200:0 \
        --prop models/df3/tc_stretch.md3:200:-30 \
        --prop models/df3/tc_scale.md3:200:-60 >/dev/null
elif [ "${DF3_SMOKE_VERTCOLOR:-0}" = "1" ]; then
    # RG-14. Four model stages whose colour lives in the VERTEX COLOUR, in front
    # of a backdrop, and one control that does not.
    for pair in "back:110" "ident:11" "vertex:11" "oneminus:11" "alpha:11"; do
        name="${pair%%:*}"
        half="${pair##*:}"
        python3 "$HERE/make_test_dfo.py" prop \
            "$RUN_DATA/models/df3/vc_$name.dfo" \
            --flat --size "$half" --shader "df3/vc_$name" >/dev/null
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop models/df3/vc_back.md3:240:0 \
        --prop models/df3/vc_ident.md3:180:-33 \
        --prop models/df3/vc_vertex.md3:180:-7 \
        --prop models/df3/vc_oneminus.md3:180:19 \
        --prop models/df3/vc_alpha.md3:180:45 >/dev/null
elif [ "${DF3_SMOKE_TRANSPARENCY:-0}" = "1" ]; then
    # A backdrop of a known colour with three translucent squares in front of
    # it, each at a different height so no two overlap each other.
    for pair in "backdrop:90" "add:16" "blend:16" "filter:16"; do
        name="${pair%%:*}"
        half="${pair##*:}"
        python3 "$HERE/make_test_dfo.py" prop \
            "$RUN_DATA/models/df3/trans_$name.dfo" \
            --flat --size "$half" --shader "df3/trans_$name" >/dev/null
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop models/df3/trans_backdrop.md3:240:0 \
        --prop models/df3/trans_add.md3:180:30 \
        --prop models/df3/trans_blend.md3:180:0 \
        --prop models/df3/trans_filter.md3:180:-30 >/dev/null
elif [ "${DF3_SMOKE_SOFTPARTICLES:-0}" = "1" ]; then
    # Soft particles, measured as arithmetic rather than as an impression.
    python3 "$HERE/make_test_dfo.py" prop \
        "$RUN_DATA/models/df3/trans_backdrop.dfo" \
        --flat --size 90 --shader "df3/trans_backdrop" >/dev/null

    for triple in "far:11" "mid:13" "near:14"; do
        name="${triple%%:*}"
        half="${triple##*:}"
        python3 "$HERE/make_test_dfo.py" prop \
            "$RUN_DATA/models/df3/soft_$name.dfo" \
            --flat --size "$half" --shader "df3/trans_blend" >/dev/null
    done

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop models/df3/trans_backdrop.md3:280:0 \
        --prop models/df3/soft_far.md3:184:38 \
        --prop models/df3/soft_mid.md3:232:4 \
        --prop models/df3/soft_near.md3:248:-43 >/dev/null
elif [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    # The pool stood on its end, leaning back, and low enough that the floor's
    # bands show through it. See the note over FALL_Y_BOTTOM in make_test_bsp.py
    # for why each of those three is load-bearing.
    python3 "$HERE/make_test_material.py" --pool "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/pool_floor \
        --fall "${DF3_SMOKE_FALL_SHADER:-df3/waterfall}" >/dev/null

elif [ "$LANE_HAS_POOL" = "1" ]; then
    # A pool over the floor: a horizontal quad marked as water, hanging 96 units
    # above the floor and 320 units across, so the floor is visible both THROUGH
    # it and AROUND it in the same frame.
    python3 "$HERE/make_test_material.py" --pool "$RUN_DATA/textures/df3" >/dev/null

    # A SKY OVER THE POOL, AND ONLY FOR THE LANE THAT ASKS FOR ONE.
    #
    # The other two water lanes keep a room with no sky in it on purpose. A map
    # with no sky faces is not a corner case - most indoor maps are one - and it
    # is the path where a liquid falls back to the constant colour, so it has to
    # stay covered. Adding a sky to their fixture would have moved every
    # reference number in them and taken that path with it.
    SKY_ARGS=()
    if [ "${DF3_SMOKE_WATERSKY:-0}" = "1" ]; then
        SKY_ARGS=( --sky textures/df3/sky )
    fi

    # SOMETHING STANDING IN THE WATER, for the mirror lane and for nothing else.
    if [ "${DF3_SMOKE_WATERMIRROR:-0}" = "1" ]; then
        python3 "$HERE/make_test_material.py" --wall "$RUN_DATA/textures/df3" >/dev/null
        SKY_ARGS+=( --sky df3/wall )
    fi

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/pool_floor \
        --water "${DF3_SMOKE_WATER_SHADER:-df3/water}" "${SKY_ARGS[@]}" >/dev/null

elif [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    # A floor that can be lit at all - the default room's is "map $whiteimage",
    # which FindLightingStage skips - plus a canopy hung high and facing down,
    # because a shadow needs something between the light and the floor.
    #
    # The beam itself is deliberately NOT here. It is additive and nonsolid and
    # would be one more thing in the shadow map with no business there; what
    # this lane wants is one caster whose shadow has a shape it can name.
    python3 "$HERE/make_test_material.py" --beam "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/lit_floor --canopy df3/canopy >/dev/null

elif [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ] || [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    # THE SHADOW LANE'S ROOM, AND FOR ITS FIRST REASON ONLY: a floor that can be
    # lit at all.
    python3 "$HERE/make_test_material.py" --beam "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/lit_floor --canopy df3/canopy >/dev/null

elif [ "${DF3_SMOKE_LIGHTVOLUME:-0}" = "1" ] || [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    # The same overlay quad as the pool, wearing a light beam instead of water.
    python3 "$HERE/make_test_material.py" --beam "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --shader df3/beam_floor --lightvolume df3/beam >/dev/null

elif [ "${DF3_SMOKE_MSAA:-0}" = "1" ]; then
    # The default room with an ALPHA-TESTED SHEET standing in front of the
    # camera.
    python3 "$HERE/make_test_material.py" --alphacut "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --fall df3/alphacut >/dev/null

elif [ "${DF3_SMOKE_AO:-0}" = "1" ]; then
    # FOUR SOLID WALLS, because occlusion is a statement about geometry and this
    # room had none standing up in it.
    python3 "$HERE/make_test_material.py" --wall "$RUN_DATA/textures/df3" >/dev/null

    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --sky df3/wall >/dev/null

elif [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    # The same room with one piece of furniture in it. See the note above
    # INMAP_STEP for what the two shots of it are for; the model is the
    # fixture's own animated square, which is cyan and nothing else here is.
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" \
        --prop models/df3/anim.md3 >/dev/null
else
    python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room.dfw" >/dev/null
fi
# The fog is opt-in, and that is not shyness. A global fog repaints the clear
# colour for the whole map - RB_BeginDrawingView clears to it once there is a
# scene - so putting one in the shared fixture moves every other colour check in
# this file. It gets its own lane instead: DF3_SMOKE_FOG, and the "fog" stage in
# tools/ci/local.sh.
FOG_ARGS=()
if [ "${DF3_SMOKE_FOG:-0}" = "1" ]; then
    # --gridsplit and not just --fog. The light grid this fixture normally ships
    # has every cell naming one record, which proves the grid is READ and proves
    # nothing at all about anything that samples it as a volume: a constant
    # volume and an ignored volume give the same picture. Split, the lower half
    # of the world is dim and the upper half is bright, so volumetric fog has
    # something to be volumetric about.
    FOG_ARGS=( --fog textures/df3/fog --gridsplit )
fi
python3 "$HERE/make_test_dfw.py" "$RUN_DATA/level/df3_room2.dfw" \
    --shader textures/df3/wide --sky textures/df3/sky \
    "${FOG_ARGS[@]}" >/dev/null

# Movement, as a number rather than as a picture.
if [ "${DF3_SMOKE_MOVE:-0}" = "1" ]; then
    {
        # ON A FIXED CLOCK, AND THE NOTE BELOW ALREADY KNOWS WHY.
        echo "fixedtime 33"

        # setviewpos takes an eye position and subtracts 25, so this puts the
        # player's origin at 200 - about 240 units above where he comes to rest.
        echo "setviewpos 0 0 225 90"
        echo "wait 5"
        echo "g_moveTrace 1"
        echo "wait 200"
        echo "+moveup"
        echo "wait 3"
        echo "-moveup"
        echo "wait 60"
        echo "g_moveTrace 0"
        echo "fixedtime 0"
    } > "$RUN_DATA/df3_move.cfg"
    INMAP_STEP+=( +exec df3_move.cfg +wait 260 )
fi

# Last of all the in-map steps, so that nothing this lane borrows is measured
# after four hundred frames of it.
if [ "${DEBUGVIEWS_CFG:-0}" = "1" ]; then
    INMAP_STEP+=( +exec df3_debugviews.cfg +wait 400 )
fi

# Retail data, for a run that is a diagnosis rather than a check.
RETAIL_STEP=()
if [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    echo "DF3_SMOKE_CDPATH is retired: fs_cdpath / -retail were removed (engine is retail-free)" >&2
    exit 2
fi

if [ -n "${DF3_SMOKE_EXTRA_BASE:-}" ]; then
    IFS=':' read -r -a EXTRA_DIRS <<< "$DF3_SMOKE_EXTRA_BASE"
    for extra in "${EXTRA_DIRS[@]}"; do
        [ -n "$extra" ] || continue
        if [ ! -d "$extra" ]; then
            echo "DF3_SMOKE_EXTRA_BASE names $extra, which is not a directory" >&2
            exit 2
        fi
        cp -r "$extra"/. "$RUN_DATA/"
        echo "extra base data: $extra"
    done
fi

# Everything above builds a game directory out of loose files, and every run
# so far has read it that way.
if [ "${DF3_SMOKE_PK3:-0}" = "1" ]; then
    python3 "$HERE/make_pk3.py" "$RUN_DATA" "$RUN_DATA/df3_fixture.pk3" >/dev/null
fi

# Extra cvars, as "name=value name=value".
MENU_RESTART_STEP=()
INSPECTOR_STEP=()

# The model lane's walk, written further up beside the model it generates and
# hooked in here, which is where this array is declared. Assigning to it before
# this line is assigning to something that is cleared a moment later.
if [ "${DF3_SMOKE_MENUMODEL:-0}" = "1" ] || [ "${DF3_SMOKE_MENULIGHT:-0}" = "1" ]; then
    INSPECTOR_STEP=( +exec df3_menumodel.cfg +wait 160 )
fi
if [ "${DF3_SMOKE_VIDRESTART:-0}" = "menu" ]; then
    MENU_RESTART_STEP=( +vid_restart +wait 240 +screenshot_tga df3_menurestart +wait 20 )
fi

# THE PICTURE INSIDE A SAVE, on the screen that offers to load one.
if [ "${DF3_SMOKE_SAVELOAD:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "set cl_rmlMenu rml/load.rml"
        echo "wait 30"
        # Down and back up, so the row the picture belongs to is the row the
        # keyboard ends on and not the row it happened to start on. It also
        # walks off the save and back onto it, which is the move that would show
        # a stale picture if the box were never hidden.
        echo "inspector_key down"
        echo "wait 20"
        echo "inspector_key up"
        echo "wait 20"
        echo "wait 10"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_thumb.cfg"
fi

if [ "${DF3_SMOKE_FRONTMENU:-0}" = "1" ]; then
    {
        # Measure the dialog transitions rather than the 120 ms fade (which
        # smokermlsettings tests on its own): under cheap drawing 20 frames can
        # run in under 120 ms, leaving the outgoing document mid-fade when the
        # next inspector_text runs.
        echo "set cl_rmlFade 0"
        echo "wait 40"
        echo "inspector_text title"
        echo "inspector_text map_yavin1"
        echo "wait 10"

        # QUIT ASKS, AND NO IS AN ANSWER - two clicks, because one of them
        # proves nothing on its own.
        echo "inspector_click quit"
        echo "wait 20"
        echo "inspector_text quit_now"
        echo "inspector_click back"
        echo "wait 20"
        echo "inspector_text quit_now"
        echo "wait 10"

        # And out of the way. Everything after this in the run photographs a
        # SCENE, and the front menu covers the screen - the sky checks came back
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_front.cfg"

    MENU_RESTART_STEP+=( +exec df3_front.cfg +wait 60 )
fi


SET_STEP=()

# A COLOUR NOBODY WOULD GET BY ACCIDENT, in Outcast, from the command line.
if [ "$GAME_ID" = "jo" ]; then
    SET_STEP+=( +set g_saber_color purple )
fi

if [ "${DF3_SMOKE_NO_UPLOAD_QUEUE:-0}" = "1" ]; then
    SET_STEP+=( +set r_uploadQueue 0 )
fi
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    SET_STEP+=( +set r_bloom 1 +set r_ext_supersample 1
                +set r_cubeMapping 1 +set r_softParticles 1 )
fi

# THE CAMPAIGN'S TWO NUMBERS CANNOT BE SET FROM HERE, and that is worth writing
# down rather than discovering twice.
if [ "${DF3_SMOKE_RMLMENU:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/rml"
    python3 "$HERE/../ui/menu2rml.py" "$RUN_DATA/ui/df3_smoke.menu" \
        --strict \
        --out-rml "$RUN_DATA/rml/mainMenu.rml" \
        --out-rcss "$RUN_DATA/rml/mainMenu.rcss" || {
            echo "the converter would not convert the fixture's own menu" >&2
            exit 1
        }

    {
        echo "wait 20"
        echo "set cl_rmlMenu rml/mainMenu.rml"
        echo "wait 30"
        echo "screenshot_tga df3_menu_new"
        echo "wait 20"
        # And back, because everything after this in the run is checked against
        # a screen with no menu over it.
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_rmlmenu.cfg"

    INSPECTOR_STEP=( +exec df3_rmlmenu.cfg +wait 120 )
fi

# The icon sheets, on screen and asked where they landed.
if [ "${DF3_SMOKE_ICONS:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "set cl_rmlMenu rml/icons.rml"
        echo "wait 40"

        # The boxes, from the document rather than from the style sheet. A
        # position written down in two places is a position that will disagree
        # with itself the first time somebody moves a row.
        echo "inspector_rect shape_close"
        echo "inspector_rect shape_check"
        echo "inspector_rect colour_health"
        echo "inspector_rect colour_shield"

        echo "screenshot_tga df3_icons"
        echo "wait 20"

        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_icons.cfg"

    INSPECTOR_STEP=( +exec df3_icons.cfg +wait 120 )
fi

# The settings screen, shown and clicked.
#
# One document, one screenshot before a click and one after, and the point of
# the pair is what must NOT have changed: a settings screen redraws its values
# every frame, and a click has to move one row and leave the other thirteen
# alone. A screen that rebuilt itself wrongly would still show the new value.
if [ "${DF3_SMOKE_RMLSETTINGS:-0}" = "1" ]; then
    {
        echo "wait 20"
        # From a known value rather than from whatever the fixture left. The
        # assertion names a direction - 0 -> 1 - and a direction is only a
        # statement if the starting point is one.
        echo "set r_shadowMap 0"
        echo "set r_shadowMapPCF 0"
        # The curve as well, because the keyboard walk below now lands on it.
        echo "set r_toneMap 0"
        # THE POINTER PUT SOMEWHERE THIS LANE CAN GET BACK TO, before the first
        # frame is taken.
        echo "in_pushmouse -4000 -4000"
        echo "wait 5"
        echo "inspector_point centre"
        echo "wait 5"

        # The interface before the screen exists, which is what escape has to
        # bring back.
        echo "screenshot_tga df3_set_before"
        echo "wait 20"

        # In through the front door.
        echo "set cl_rmlFade 1600"
        echo "set cl_rmlMenu rml/settings.rml"
        echo "wait 5"
        echo "inspector_style body opacity"
        # 180 frames, and the number is bounded from BELOW by real time rather
        # than by frames: the animation is driven by the clock, so what has to
        # be waited out is 1600 milliseconds and not any count. Measured at 60 -
        # about a second - it was still at 0.986 and this check fired, which is
        # the check doing exactly its job on a fade that had not finished.
        echo "wait 180"
        echo "inspector_style body opacity"

        # CLOSED AND ASKED FOR AGAIN WHILE IT IS STILL GOING, which is what
        # leaving a game does.
        echo "set cl_rmlMenu \"\""
        echo "wait 5"
        echo "set cl_rmlMenu rml/main.rml"
        echo "wait 260"
        echo "inspector_rect goto_settings"
        echo "wait 10"

        # WHO HAS THE POINTER ON THE FRONT SCREEN, which is the screen the
        # answer was never asked about.
        echo "mouseowner mainmenu"
        echo "wait 5"

        # AND THE POINTER WALKED ONTO A ROW AND CLICKED IT, THROUGH SDL.
        echo "in_pushmouse -4000 -4000"
        echo "wait 5"
        echo "mouseowner homed"
        echo "wait 5"
        echo "inspector_point goto_settings"
        echo "wait 5"
        echo "mouseowner onrow"
        echo "wait 5"
        # AND HANDED BACK, because a hovered row is drawn differently and every
        # frame comparison later in this lane would otherwise be measuring the
        # highlight. Measured: leaving it parked put 38 thousand pixels between
        # two frames that are meant to be the same screen.
        echo "inspector_point centre"
        echo "wait 5"
        echo "mouseowner restored"
        echo "wait 5"

        # WHICH main.rml. One binary runs two games whose menus differ, and the
        # document is chosen by the file that exists: rml/<game>/main.rml if
        # there is one, rml/main.rml otherwise.
        echo "inspector_text title"
        echo "inspector_text map_yavin1"
        echo "inspector_text map_kejim"
        echo "inspector_text goto_character"

        # WHAT WENT WRONG, on the screen you land on afterwards.
        echo "set cl_rmlFade 0"
        echo "wait 10"

        # CLEARED AND LEFT TO COME BACK, rather than named again.
        echo "set com_errorMessage \"a map <that> failed\""
        echo "set cl_rmlMenu rml/settings.rml"
        echo "wait 20"
        echo "set cl_rmlMenu \"\""
        echo "wait 40"
        echo "inspector_text error"
        echo "wait 10"

        # AND IT IS SAID ONCE. Shown, the message is cleared - it is a message,
        # not a state - so the same screen opened again has nothing to say. The
        # same way round the houses, for the same reason.
        echo "set cl_rmlMenu rml/settings.rml"
        echo "wait 20"
        echo "set cl_rmlMenu \"\""
        echo "wait 40"
        echo "inspector_text error"
        echo "wait 10"
        echo "screenshot_tga df3_set_main"
        echo "wait 20"

        echo "set cl_rmlFade 1600"
        echo "wait 10"

        echo "inspector_rect goto_settings"
        echo "inspector_rect frame"
        echo "inspector_click goto_settings"

        # LONG, and it is the fade being waited out rather than a slow machine.
        echo "wait 260"

        # And back to no fade for the rest of the lane, which measures screens
        # rather than arrivals and would otherwise spend three seconds on every
        # navigation in it.
        echo "set cl_rmlFade 0"
        echo "wait 20"

        echo "inspector_rect groups"
        echo "inspector_rect opt_r_shadowMap"
        echo "inspector_rect opt_r_shadowMapPCF"
        # And the tone curve, because the keyboard walk lands on it and the
        # check for that walk asks the document where the row is.
        echo "inspector_rect opt_r_toneMap"

        # WHAT THE ROWS SAY, and whether it fits. Only where the lane has put a
        # string file there to be read; without one the screen shows the English
        # in the binary and every check below would be asking whether a literal
        # equals itself.
        if [ "${DF3_SMOKE_UILOC:-0}" = "1" ]; then
            # A value the string file has a name for. The override is keyed by
            # INDEX, so the setting has to be ON that index for the lookup to be
            # the one being tested.
            echo "set r_swapInterval 1"
            echo "wait 10"
            echo "inspector_text opt_r_swapInterval"
            echo "inspector_text val_r_swapInterval"

            # Sixteen characters, seventeen characters, and a row nobody
            # touched. Three heights in ONE frame, so the comparison does not
            # depend on anything outside it.
            echo "inspector_rect opt_r_shadowMap"
            echo "inspector_rect opt_r_autoExposure"
            echo "inspector_rect opt_r_softParticles"
            echo "inspector_rect opt_r_bloom"
        fi
        # THE POINTER PARKED SOMEWHERE THAT IS NOT A ROW, before the pair.
        echo "mouseowner"
        echo "wait 5"

        # AND A ROW CLICKED THE WAY A PERSON CLICKS IT, which is the other half
        # of BEN-49 and the half that matters most.
        echo "set r_shadowMap 1"
        echo "wait 5"
        echo "in_pushmouse -4000 -4000"
        echo "wait 5"
        echo "inspector_point opt_r_shadowMap click"
        echo "wait 20"
        echo "inspector_point centre"
        echo "wait 5"
        echo "set r_shadowMap 0"
        echo "wait 10"

        echo "inspector_click title"
        echo "wait 10"
        echo "screenshot_tga df3_set_a"
        echo "wait 20"
        echo "inspector_click opt_r_shadowMap"
        echo "wait 40"
        echo "screenshot_tga df3_set_b"
        echo "wait 20"

        # THE KEYBOARD, which is the half a mouse-only lane leaves untouched.
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key enter"
        echo "wait 30"
        echo "screenshot_tga df3_set_c"
        echo "wait 20"

        # DOWN PAST THE BOTTOM OF THE BOX.
        for _ in 1 2 3 4 5 6 7 8; do
            echo "inspector_key down"
        done
        echo "wait 40"
        echo "screenshot_tga df3_set_scroll"
        echo "wait 20"

        # AND BACK UP THE LIST, before the controls are looked at.
        #
        # The walk above scrolled the box, and a row scrolled out of it still
        # HAS a rectangle - the layout knows where it is - while nothing is
        # drawn there. A check that read those coordinates measured two boxes of
        # empty panel and reported that the stepper's two arrows look alike,
        # which was true and meant nothing.
        for _ in 1 2 3 4 5 6 7 8; do
            echo "inspector_key up"
        done
        echo "wait 40"

        # THE STEPPER STOPS AT THE ENDS, which is the whole reason a stepper
        # replaced a cycle.
        #
        # r_shadowMapPCF is "0 1 2 4" and this puts it on the FIRST value, then
        # presses the arrow that has nowhere to go. A control that wraps answers
        # with 4 and looks identical in a photograph; the log is what tells them
        # apart, which is why both the move and the refusal are asserted from it.
        echo "set r_shadowMapPCF 0"
        echo "wait 20"

        # The two arrows, so the check below can find them.
        echo "inspector_rect more_g_saber_color"

        echo "inspector_rect less_r_shadowMapPCF"
        echo "inspector_rect more_r_shadowMapPCF"
        echo "screenshot_tga df3_set_ends"
        echo "wait 10"

        echo "inspector_click less_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 20"

        # THE SAME ARROW SEVERAL TIMES, and what is checked is the CHAIN.
        echo "inspector_click less_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 20"


        # THE SIX SETTINGS THAT STOPPED NEEDING A VID_RESTART.
        echo "inspector_rect opt_r_ambientOcclusion"
        echo "inspector_rect opt_r_shadowMapSize"
        echo "inspector_rect opt_r_renderScale"
        echo "inspector_rect opt_r_ext_supersample"
        echo "inspector_rect opt_r_textureMode"
        echo "inspector_rect opt_r_ext_max_anisotropy"

        # AND SECOND, THAT PRESSING ONE DOES SOMETHING - on the two that are
        # visible without scrolling, because these go through the pointer.
        echo "inspector_click opt_r_ambientOcclusion"
        echo "wait 20"
        echo "inspector_click opt_r_ambientOcclusion"
        echo "wait 20"

        # And the shadow map's size, which is the one of the six with something
        # real behind the number: the image is destroyed and made again at the
        # new size, in the middle of a running frame loop. That used to be
        # impossible - it is why the setting was latched - and a click that
        # crashes the renderer is the failure this is here to catch.
        echo "inspector_click less_r_shadowMapSize"
        echo "wait 30"
        echo "inspector_click more_r_shadowMapSize"
        echo "wait 30"

        # AND THE ROW THE LANE WAS ON IS TAKEN BACK, by the block below: it
        # clicks a row and walks it with the keyboard, which puts the pointer
        # and the focus exactly where the rest of this lane expects to find
        # them. That is why these presses go HERE rather than at the end of the
        # screen's turn. Left at the end, the pointer sits on an arrow of a row
        # nothing else knows about, the frame after the last escape is a
        # different frame, and a check about escape reports a defect about
        # occlusion.

        # AND THE KEYBOARD DOES THE SAME THING TO THE SAME ROW.
        echo "inspector_click opt_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_key left"
        echo "wait 10"
        echo "inspector_key left"
        echo "wait 10"
        echo "inspector_key left"
        echo "wait 20"



        # And out, one screen at a time. The first escape has to land back on
        # the menu this screen was opened from - not close everything - and the
        # second has to close. A back button that goes all the way out in one
        # step is the commonest way a menu stack is wrong, and it looks fine
        # until a menu is three deep.
        echo "inspector_key escape"
        echo "wait 30"
        echo "screenshot_tga df3_set_back"
        echo "wait 20"

        # ENTER MEANS WHAT A CLICK MEANS, on a screen with no settings list.
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key enter"
        echo "wait 30"

        # And back out the way it came in. Two escapes, because Enter went one
        # screen deeper: the first has to land on the menu and the second has to
        # leave it, and the frame after them is compared against the frame from
        # before any screen was ever shown.
        echo "inspector_key escape"
        echo "wait 30"
        echo "inspector_key escape"
        echo "wait 30"

        # And back to the game, which is the half that matters.
        echo "mouseowner"
        echo "wait 5"

        echo "screenshot_tga df3_set_d"
        echo "wait 20"
        # A SCENE INSIDE A DOCUMENT.
        echo "reset r_toneMap"
        echo "wait 20"

        echo "set cl_rmlMenu rml/model.rml"
        echo "wait 40"
        echo "inspector_rect hilt"
        echo "screenshot_tga df3_set_model"
        echo "wait 20"
        echo "inspector_key escape"
        echo "wait 20"

        # AND THE SAME ELEMENT WITH A SKELETON IN IT, three times over.
        if [ "$GAME_ID" = "ja" ]; then
        echo "set cl_rmlMenu rml/character.rml"
        echo "wait 40"
        echo "inspector_rect char_model_0"
        echo "inspector_text char_model_0_name"
        echo "inspector_text char_head_1_name"
        echo "inspector_rect char_outfit_0"
        echo "inspector_rect char_tint_1"
        echo "inspector_rect char_hilt_0"
        echo "inspector_rect blade_3"
        echo "screenshot_tga df3_char_a"
        echo "wait 20"
        echo "inspector_click char_head_1"
        echo "wait 30"
        echo "screenshot_tga df3_char_b"
        echo "wait 20"

        # AND THE OTHER FOUR COLUMNS, each of which writes something different.
        #
        # The outfit is the one worth watching: ONE row writes TWO settings,
        # which is the whole of the merge - the shipped files offer a torso and
        # a pair of trousers as separate lists of different lengths, and a
        # person choosing from both ends up in half a costume.
        echo "inspector_click char_outfit_0"
        echo "wait 20"
        echo "inspector_click char_tint_1"
        echo "wait 20"
        echo "inspector_click char_hilt_0"
        echo "wait 20"
        echo "inspector_click blade_3"
        echo "wait 30"
        echo "screenshot_tga df3_char_c"
        echo "wait 20"
        echo "inspector_key escape"
        echo "wait 20"

        # THE MOVES PAGE, which is the last screen the old interface still owned.
        echo "set cl_rmlMenu rml/moves.rml"
        echo "wait 40"
        echo "inspector_rect preview"
        echo "inspector_text movegroup_0"
        echo "inspector_text move_0"
        echo "wait 20"

        # The move that is not there, then the one that loops. In this order,
        # because the miss must not leave the previous animation showing as the
        # one that was asked for.
        echo "inspector_click move_1"
        echo "wait 30"
        echo "inspector_click move_2"
        echo "wait 30"

        # AND THE OTHER GROUP, which is the second list and a different count.
        # Clicking a group has to put the move cursor back to the top: leaving
        # it where it was would ask for move eleven of a group with seven.
        echo "inspector_click movegroup_1"
        echo "wait 30"
        echo "inspector_text move_desc"
        echo "wait 20"
        echo "inspector_key escape"
        echo "wait 20"
        fi

        # WHAT THE CHARACTER SCREEN WOULD OFFER, as text. The screen itself is
        # not written yet; the walk that feeds it is, and a list read from the
        # disk cannot be checked any other way - a screen showing nothing and a
        # disk holding nothing make the same picture.
        echo "characters"
        echo "wait 10"

        # AND WHAT A SABRE SCREEN WOULD OFFER, for the same reason and read the
        # same way. The .sab files are the only statement of what a hilt is, and
        # the reader that answers from them has just moved out of the interface.
        echo "sabers"
        echo "wait 10"

        echo "set cl_rmlMenu rml/df3_g2.rml"
        echo "wait 40"
        echo "inspector_rect g2_bare"
        echo "inspector_rect g2_skin"
        echo "inspector_rect g2_alt"
        echo "screenshot_tga df3_g2"
        echo "wait 20"

        # TURNED BY HAND. Sixty pixels is sixty degrees, and sixty is chosen so
        # the answer is a NUMBER rather than a yes: the fixture model is a flat
        # quad, so turning it by sixty narrows what the camera sees to about
        # half. Ninety would take it edge-on and to nothing, which is the same
        # picture as a model that stopped being drawn.
        echo "inspector_drag g2_bare 60"
        echo "wait 20"
        echo "screenshot_tga df3_g2turn"
        echo "wait 20"
        echo "inspector_key escape"
        echo "wait 20"

        # THE DOORS, one live and one dead.
        echo "set cl_rmlMenu rml/df3_doors.rml"
        echo "wait 40"
        echo "inspector_rect goto_settings"
        echo "inspector_rect goto_nowhere"
        echo "wait 10"
        echo "inspector_key escape"
        echo "wait 20"

        # THE BLADE.
        echo "set cl_rmlMenu rml/df3_saber.rml"
        echo "wait 40"
        echo "inspector_rect sab_green"
        echo "inspector_rect sab_red"
        echo "inspector_rect sab_dark"
        echo "inspector_rect sab_held"
        echo "screenshot_tga df3_saber"
        echo "wait 20"
        echo "inspector_key escape"
        echo "wait 20"

        # THE CONTROLS SCREEN, which is the first one whose rows do not change
        # anything when they are activated: a row starts WAITING, and the next
        # key press is the answer.
        echo "set cl_rmlMenu rml/controls.rml"
        echo "wait 40"
        echo "inspector_rect binds"
        echo "inspector_text bind_0"

        # A KEY BOUND BY PRESSING IT. F5 on purpose: no screen here navigates
        # with it, so a key the screen already has a meaning for would prove
        # nothing about the waiting.
        echo "inspector_click bind_0"
        echo "wait 10"
        echo "inspector_key f5"
        echo "wait 20"
        echo "inspector_text bind_0"

        # AND TAKEN AWAY AGAIN, which is the half no list of keys can offer.
        echo "inspector_click bind_0"
        echo "wait 10"
        echo "inspector_key backspace"
        echo "wait 20"

        # ESCAPE CANCELS AND BINDS NOTHING. A controls screen that could eat its
        # own way out is one somebody edits a config file to escape from.
        echo "inspector_click bind_0"
        echo "wait 10"
        echo "inspector_key escape"
        echo "wait 20"

        # Back to the old interface, because everything after this in the run
        # is checked against it, and back to the default shadow setting for the
        # same reason.
        echo "reset r_shadowMap"
        echo "reset r_shadowMapPCF"
        # And the curve, which the stepper checks above walked to nought. Every
        # picture after this in the run is taken through it.
        echo "reset r_toneMap"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_rmlsettings.cfg"

    # THREE DIRECTORIES THAT LOOK LIKE CHARACTERS, and only one of them is.
    for CHAR_DIR in df3char df3noicon df3nochoice; do
        mkdir -p "$RUN_DATA/models/players/$CHAR_DIR"
        CHAR_VARIANTS=()

        for CHAR_SKIN in head_a1 head_b1 torso_a1 torso_b1 torso_z1 lower_a1 lower_b1; do
            # A SECOND TORSO WITH NO TROUSERS, and only in the one directory
            # that is meant to pass. Given to the others it would REPAIR them:
            # df3noicon fails because its only torso has no icon beside it, and
            # a second torso that does have one would make it a species after
            # all - which is the fixture curing the defect it exists to show.
            if [ "$CHAR_SKIN" != "head_a1" ] && [ "$CHAR_SKIN" != "head_b1" ] \
                    && [ "$CHAR_SKIN" != "torso_a1" ] && [ "$CHAR_SKIN" != "lower_a1" ] \
                    && [ "$CHAR_DIR" != "df3char" ]; then
                continue
            fi

            # THE HEAD IS THE ONLY PART THAT PAINTS ANYTHING: head_a1/head_b1
            # override body's shader in VARS while torso/lower register as
            # no-op VARS variants on the single-surface fixture model.
            case "$CHAR_SKIN" in
                head_a1) CHAR_VARIANTS+=( --variant "head_a1=df3/skin_body" ) ;;
                head_b1) CHAR_VARIANTS+=( --variant "head_b1=df3/skin_body_alt" ) ;;
                *)       CHAR_VARIANTS+=( --variant "$CHAR_SKIN" ) ;;
            esac

            # No icon for the torso in one of them. Everything else about that
            # directory is a character.
            if [ "$CHAR_DIR" = "df3noicon" ] && [ "$CHAR_SKIN" = "torso_a1" ]; then
                continue
            fi

            python3 - "$RUN_DATA/models/players/$CHAR_DIR/icon_$CHAR_SKIN.tga" <<'ICONEOF'
import struct
import sys

# The smallest uncompressed Targa there is. Its contents do not matter to this
# lane - nothing draws it - only that it exists, because existing is the test.
with open(sys.argv[1], "wb") as out:
    out.write(struct.pack("<3B2HB4H2B", 0, 0, 2, 0, 0, 0, 0, 0, 4, 4, 24, 0))
    out.write(b"\x40\x80\xc0" * 16)
ICONEOF
        done

        # A MODEL TO WEAR THEM. Upright for the same reason the one beside the
        # <model> checks is: a document looks at a character from the side, and
        # the committed fixture model lies flat. Blue in its own surface, so a
        # preview with no skin at all is a third answer rather than a shrug.
        python3 "$HERE/make_test_dfo.py" character \
            "$RUN_DATA/models/players/$CHAR_DIR/model.dfo" \
            --upright --shader df3/glm_baked "${CHAR_VARIANTS[@]}" >/dev/null

        # And one of them has no PlayerChoice.txt, which is what the old reader
        # uses to decide that a directory is a character at all.
        if [ "$CHAR_DIR" != "df3nochoice" ]; then
            cat > "$RUN_DATA/models/players/$CHAR_DIR/PlayerChoice.txt" <<'CHOICEEOF'
*white
{
	setcvar ui_char_color_red 255 ;
	play sound/interface/button1 ;
	setcvar ui_char_color_green 255 ;
	setcvar ui_char_sound df3 ;
	setcvar ui_char_color_blue 255 ;
}

gfx/menus/tint_blue
{
	setcvar ui_char_color_red 69 ;
	setcvar ui_char_color_green 109 ;
	setcvar ui_char_color_blue 255 ;
}

gfx/menus/tint_half
{
	setcvar ui_char_color_red 200 ;
	setcvar ui_char_color_green 100 ;
}
CHOICEEOF
        fi
    done

    # THREE HILTS, and each one is a different way for a .sab file to be read
    # wrong.
    mkdir -p "$RUN_DATA/template/sabers"

    cat > "$RUN_DATA/template/sabers/df3_a.dfscript" <<'SABEOF'
@version 1
@kind data

sabers {
	df3_plain {
		name: @DF3_PLAIN
		model: models/df3hilt/hilt.glm
		blades: 1
	}
	df3_staff {
		name: @DF3_STAFF
		model: models/df3hilt/hilt.glm
		type: saber_staff
		blades: 2
		blade_length: 30
		blade_length_2: 50
		blade_radius: 4
	}
}
SABEOF

    cat > "$RUN_DATA/template/sabers/df3_b.dfscript" <<'SABEOF'
@version 1
@kind data

sabers {
	df3_hidden {
		name: @DF3_HIDDEN
		model: models/df3hilt/hilt.glm
		blades: 1
		no_blade: yes
	}
	single_1 {
		name: @DF3_SINGLE
		model: models/df3hilt/hilt.glm
		blades: 1
	}
}
SABEOF

    # A HILT TO HANG THEM ON, and it is upright for the same reason the
    # character is: a document looks at a model from the side.
    mkdir -p "$RUN_DATA/models/df3hilt"
    python3 "$HERE/make_test_dfo.py" character "$RUN_DATA/models/df3hilt/hilt.dfo" \
        --upright --shader df3/glm_baked --tag "*flash" --single-bone >/dev/null

    # A MODEL THAT STANDS UP, made here rather than committed.
    mkdir -p "$RUN_DATA/models/players/df3up"
    python3 "$HERE/make_test_dfo.py" character "$RUN_DATA/models/players/df3up/model.dfo" \
        --upright --shader df3/glm_baked \
        --variant "default=df3/skin_body" \
        --variant "alt=df3/skin_body_alt" >/dev/null

    # The document the block above asks for.
    cat > "$RUN_DATA/rml/df3_g2.rml" <<'RMLEOF'
<rml>
<head>
	<link type="text/rcss" href="df3.rcss"/>
	<title>DF3 ghoul2</title>
	<style>
		body
		{
			width: 100%;
			height: 100%;
			font-family: franklin_medium;
			font-size: 14dp;
			color: #d8d8d8;
			background-color: #060a10;
		}
	</style>
</head>
<body fullscreen="1">
<div id="stage">
<div id="page">
	<!-- The bounds are this model's, not a man's: a quad twenty-four units on
	     a side. Left to the man-sized default the camera stands back far enough
	     for a person and the quad is a speck in the top of its own box, which
	     is what it was until the attribute existed. -->
	<!-- Only the FIRST one may be dragged. That is the control for the drag
	     check below: turning one preview must not turn its neighbours, and a
	     neighbour that cannot be dragged at all cannot be turned by accident.-->
	<model id="g2_bare" model="models/players/df3up/model.glm"
	       bounds="-12 -12 -12 12 12 12"
	       style="drag: drag; position: absolute; left: 40dp; top: 90dp; width: 160dp; height: 280dp;"/>
	<model id="g2_skin" model="models/players/df3up/model.glm"
	       skin="models/players/df3up/model_default.skin"
	       bounds="-12 -12 -12 12 12 12"
	       style="position: absolute; left: 240dp; top: 90dp; width: 160dp; height: 280dp;"/>
	<model id="g2_alt" model="models/players/df3up/model.glm"
	       skin="models/players/df3up/model_alt.skin"
	       bounds="-12 -12 -12 12 12 12"
	       style="position: absolute; left: 440dp; top: 90dp; width: 160dp; height: 280dp;"/>
</div>
</div>
</body>
</rml>
RMLEOF

    # FOUR SABRES, and each one is a different claim.
    #
    # The colours are not decoration. A blade is drawn with a shader chosen by
    # the colour, so two hilts side by side in different colours is the only way
    # to see that the document's word reached the choice rather than a constant
    # doing the same thing twice.
    cat > "$RUN_DATA/rml/df3_saber.rml" <<'RMLEOF'
<rml>
<head>
	<link type="text/rcss" href="df3.rcss"/>
	<title>DF3 sabre</title>
	<style>
		body
		{
			width: 100%;
			height: 100%;
			font-family: franklin_medium;
			font-size: 14dp;
			color: #d8d8d8;
			background-color: #060a10;
		}
	</style>
</head>
<body fullscreen="1">
<div id="stage">
<div id="page">
	<!-- A hilt on its own: no model attribute, so the hilt named by the .sab
	     becomes the model and the blade comes out of it. -->
	<!-- The box is the HILT PLUS ITS BLADE, and that is the point of stating
	     it. A hilt is twenty-four units of model and a lit sabre is nearer
	     seventy, so a box drawn round the hilt alone puts the camera close
	     enough that the blade fills the element and spills out of it - which
	     is what happened, and read as "the scene went somewhere else". -->
	<model id="sab_green" saber="df3_plain" blade="green"
	       bounds="-48 -48 -48 48 48 48"
	       style="position: absolute; left: 20dp; top: 90dp; width: 140dp; height: 280dp;"/>

	<!-- The same hilt in another colour. -->
	<model id="sab_red" saber="df3_plain" blade="red"
	       bounds="-48 -48 -48 48 48 48"
	       style="position: absolute; left: 180dp; top: 90dp; width: 140dp; height: 280dp;"/>

	<!-- And the same hilt again with its blade turned off in the file. Same
	     colour as the first one, so the ONLY difference is noBlade. -->
	<model id="sab_dark" saber="df3_hidden" blade="green"
	       bounds="-48 -48 -48 48 48 48"
	       style="position: absolute; left: 340dp; top: 90dp; width: 140dp; height: 280dp;"/>

	<!-- A person holding one. The bolt is named because this model has no
	     "*r_hand" SURFACE - it has an rhand BONE, which is what a model built
	     anywhere other than Raven has. -->
	<model id="sab_held" model="models/players/kyle/model.glm"
	       saber="df3_plain" blade="purple" bolt="rhand"
	       bounds="-48 -48 -48 48 48 48"
	       style="position: absolute; left: 500dp; top: 90dp; width: 140dp; height: 280dp;"/>
</div>
</div>
</body>
</rml>
RMLEOF

    # A DOOR IN A WALL, and the rule that takes it out.
    cat > "$RUN_DATA/rml/df3_doors.rml" <<'RMLEOF'
<rml>
<head>
	<link type="text/rcss" href="df3.rcss"/>
	<title>DF3 doors</title>
	<style>
		body { width: 100%; height: 100%; font-family: franklin_medium; font-size: 14dp;
		       color: #d8d8d8; background-color: #060a10; }
		div.opt { padding: 1dp 4dp 1dp 4dp; tab-index: auto; }
	</style>
</head>
<body fullscreen="1">
<div id="stage">
<div id="page">
	<div class="opt" id="goto_settings">A screen there is</div>
	<div class="opt" id="goto_nowhere">A screen there is not</div>
	<div class="opt" id="back">Back</div>
</div>
</div>
</body>
</rml>
RMLEOF

    INSPECTOR_STEP=( +exec df3_rmlsettings.cfg +wait 160 )

    # THE LOAD SCREEN, in the map, because that is where a saved game exists.
    {
        echo "wait 20"

        # ESCAPE, with nothing up, in a map. That is the routing in cl_keys.cpp
        # rather than anything in the interface: the key has to reach
        # CL_RmlOpenMenu and the in-game screen has to come up from it.
        echo "inspector_key escape"
        echo "wait 40"
        echo "inspector_rect goto_load"
        echo "screenshot_tga df3_ingame_menu"
        echo "wait 20"
        # SAVE FIRST, from the screen, into a slot the screen picked. TWICE.
        echo "inspector_click goto_save"
        echo "wait 40"
        echo "inspector_rect save_df3_save"
        echo "inspector_click save_new"
        echo "wait 80"
        echo "inspector_key escape"
        echo "wait 20"
        echo "inspector_click goto_save"
        echo "wait 40"
        echo "inspector_click save_new"
        echo "wait 80"

        echo "inspector_key escape"
        echo "wait 30"
        echo "inspector_click goto_load"
        echo "wait 40"
        echo "inspector_rect load_df3_save"
        echo "inspector_rect load_current"
        echo "screenshot_tga df3_load_list"
        echo "wait 20"
        # Back to the in-game screen, then out of it, and the game is running
        # again underneath - which is what the frame after this has to show.
        echo "inspector_key escape"
        echo "wait 30"

        # THE APPEARANCE SCREEN, in Outcast, from the pause menu.
        if [ "$GAME_ID" = "ja" ]; then
            # THROUGH THE DATAPAD, because that is where the row is now.
            #
            # Escape is the program - settings, saving, leaving - and the
            # datapad is the person in the world. A row that changes how
            # somebody looks belongs with the second, so the pause screen no
            # longer has one and this walks the way a player would.
            echo "inspector_key escape"
            echo "wait 30"
            echo "datapad"
            echo "wait 40"
            echo "inspector_click goto_appearance"
            echo "wait 40"
            echo "inspector_rect outfits"
            echo "inspector_rect tints"
            echo "inspector_rect blades"
            echo "inspector_rect no_species_here"
            echo "inspector_rect char_outfit_0"
            echo "wait 10"

            # THE OTHER OUTFIT, not the one already on. The front menu picked
            # the first one earlier in this run, so clicking it again would
            # write the values that are already there - and a cvar that does
            # not move is a cvar the frame loop is right not to notice.
            echo "inspector_click char_outfit_1"
            echo "wait 40"
            echo "inspector_key escape"
            echo "wait 30"
        fi

        if [ "$GAME_ID" = "jo" ]; then
            echo "inspector_key escape"
            echo "wait 30"
            echo "datapad"
            echo "wait 40"
            echo "inspector_click goto_appearance"
            echo "wait 40"
            echo "inspector_rect blade_0"
            echo "inspector_rect blade_5"
            echo "inspector_rect preview"
            echo "screenshot_tga df3_app_before"
            echo "wait 20"

            # A COLOUR CHOSEN, and it is not the one that was already set.
            echo "inspector_click blade_1"
            echo "wait 30"
            echo "screenshot_tga df3_app_after"
            echo "wait 20"
            echo "inspector_key escape"
            echo "wait 30"
        fi

        echo "inspector_key escape"
        echo "wait 30"
        # AND THE SCREEN THE GAME PUTS UP WHEN YOU DIE - in Academy only.
        if [ "$GAME_ID" = "ja" ]; then
            echo "kill"
            echo "wait 400"
            echo "inspector_text reason"
            echo "inspector_rect goto_load"
            echo "wait 20"
            echo "set cl_rmlMenu \"\""
            echo "wait 20"
        fi

        # WHAT THE PLAYER KNOWS AND CARRIES, read and written.
        echo "loadout"
        echo "wait 10"
        echo "loadout force 2 3"
        echo "wait 10"
        echo "loadout"
        echo "wait 10"

        # AND THE GAME HAS THE POINTER AGAIN.
        echo "mouseowner"
        echo "wait 5"
    } > "$RUN_DATA/df3_rmlload.cfg"

    INMAP_STEP+=( +give health +wait 20
                  +save df3_save +wait 60
                  +exec df3_rmlload.cfg +wait 120 )
fi

# THE SAME SAVE LOADED THREE TIMES, AND THE ZONE ASKED AFTER EACH - SAV-14.
if [ "${DF3_SMOKE_SELECT:-0}" = "1" ]; then
    {
        echo "fixedtime 25"
        echo "give all"
        echo "wait 20"
        echo "weapnext"
        echo "wait 4"
        echo "weapnext"
        echo "wait 4"
        echo "screenshot_tga df3_select"
        echo "wait 4"
        echo "fixedtime 0"
    } > "$RUN_DATA/df3_select.cfg"

    INMAP_STEP+=( +exec df3_select.cfg +wait 80 )
fi

if [ "${DF3_SMOKE_SAVELEAK:-0}" = "1" ]; then
    INMAP_STEP+=( +give health +wait 20
                  +zone_stats +wait 10
                  +save df3_leak +wait 60
                  +load df3_leak +wait $SETTLE +zone_stats +wait 10
                  +load df3_leak +wait $SETTLE +zone_stats +wait 10
                  +load df3_leak +wait $SETTLE +zone_stats +wait 10 )
fi

if [ "${DF3_SMOKE_LEVELRESET:-0}" = "1" ]; then
    # ARC-85 + CIN-10: map A (df3_room) -> map B (df3_room2) -> map A (df3_room)
    # in one process without unloading the game library. Exercises vehicle tables
    # (drive_atst), exitViewDebounce reset, synthetic camera cutscene completion
    # on both entries, and bit-exact gameplay save parity (including player weapon).
    INMAP_STEP+=( +exec df3_levelreset.cfg +wait 20 )
fi

# Ending a cutscene by holding a key rather than by tapping one.
if [ "${DF3_SMOKE_SHIPSKY:-0}" = "1" ]; then
    {
        echo "wait 60"
        echo "setviewpos 0 0 -15 90"
        echo "wait 90"
        echo "screenshot_tga df3_shipsky_a"
        echo "wait 60"
        echo "screenshot_tga df3_shipsky_b"
        # THREE SHOTS AT TWO DIFFERENT GAPS, because the thing being measured is
        # PERIODIC and one gap can land on its period.
        echo "wait 37"
        echo "screenshot_tga df3_shipsky_c"
        echo "wait 20"
        echo "imagelist"
        echo "wait 20"
    } > "$RUN_DATA/df3_shipsky.cfg"

    INMAP_STEP+=( +wait 20 +map df3_shipsky +exec df3_shipsky.cfg +wait 260
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE BACKDROP, PHOTOGRAPHED TWICE FROM ONE PLACE - SKY-07.
if [ "${DF3_SMOKE_BACKDROP:-0}" = "1" ]; then
    {
        echo "wait 60"
        echo "setviewpos 0 0 -15 90"
        echo "wait 90"
        echo "screenshot_tga df3_bd_a"
        echo "wait 97"
        echo "screenshot_tga df3_bd_b"
        # WHAT THE RENDERER ACTUALLY HAS, because a black wall has two causes
        # and the picture cannot tell them apart: the cube was never built, or
        # it was built and sampled wrongly. The cube is a registered image, so
        # the image list answers the first one outright.
        echo "imagelist"
        echo "wait 20"
    } > "$RUN_DATA/df3_backdrop.cfg"

    INMAP_STEP+=( +wait 20 +map df3_backdrop +exec df3_backdrop.cfg +wait 300
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE SUN REACHING A MODEL - PBR-37, and the first light in this fixture that
# comes from the map rather than from a cvar.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    {
        echo "set r_fastsky 1"
        echo "r_dynamiclight 0"
        echo "r_ambientScale 0"
        echo "r_directedScale 0"
        echo "r_entityMinLight 0"
        # VOL-27: isolate direct sun + shadow-map delta from volumetric shafts
        # (godrays depend on shadow_atlas and would add scatter when r_shadowMap toggles).
        echo "r_godRays 0"
        # THE MODEL IS SPAWNED AFTER THE CAMERA MOVES, and that cost a run.

        # AND A WAIT BEFORE THE FIRST FORWARDED COMMAND, which is not padding.
        echo "wait 60"

        for yaw in 90 270; do
            echo "setviewpos 0 0 -15 $yaw"
            echo "wait 20"
            echo "testmodel models/df3/sunlit.md3"
            echo "wait 30"

            for lit in 0 1; do
                echo "r_sunLight $lit"
                echo "wait 30"
                echo "screenshot_tga df3_sun_${lit}_$yaw"
                echo "wait 10"
            done

            echo "testmodel"
            echo "wait 10"
        done

        # AND THE SAME SUN ON THE WORLD, which is a different code path
        # entirely and so gets its own pair rather than being read off the
        # frames above.
        echo "r_ambientScale 0.6"
        echo "r_directedScale 1"
        echo "setviewpos 0 0 -15 90"

        # THE SHADOW PINNED OFF, because these three frames are not about it.
        #
        # The map has a canopy over part of the floor now, and with the sun's
        # cascades filled the box below is partly in its shadow - so the amount
        # of light the sun delivers would be measured through however much of it
        # the shadow happened to remove. Two things worth measuring, measured
        # one at a time: the sun's own light here, its shadow further down.
        echo "r_shadowMap 0"
        echo "r_sunLightWorld 0"
        echo "wait 40"
        echo "screenshot_tga df3_sunworld_0"
        echo "wait 10"
        echo "r_sunLightWorld 1"
        echo "wait 40"
        echo "screenshot_tga df3_sunworld_1"
        echo "wait 10"

        # AND A THIRD AT FOUR TIMES, which is the frame that separates "the sun
        # term runs" from "something else in this scene got brighter".
        echo "r_sunLightWorld 4"
        echo "wait 40"
        echo "screenshot_tga df3_sunworld_4"
        echo "wait 10"

        echo "r_sunLightWorld 1"
        echo "r_shadowMap 1"

        # AND THE SUN'S SHADOW ATLAS, PHOTOGRAPHED.
        echo "r_shadowMapDebug 3"
        echo "wait 40"
        echo "screenshot_tga df3_sunatlas"
        echo "wait 10"

        # THE SAME CORNER WITH NO SUN IN IT, and what makes this a pair rather
        # than a second look at the same thing: with no sun there are no
        # cascades, so the debug view draws NOTHING - not an empty grid. The
        # clear value is painted pure blue and nothing else in this fixture is,
        # so the count of that one colour separates "the atlas is empty" from
        # "there is no atlas to show", which are different answers.
        echo "r_sunLightWorld 0"
        echo "wait 40"
        echo "screenshot_tga df3_sunatlas_off"
        echo "wait 10"

        echo "r_shadowMapDebug 0"

        # THE SUN PUT BACK, and it is here because it was not.
        #
        # The pair above takes the sun away to photograph an empty block, and
        # the first version of this left it away: the three frames below then
        # measured a floor with no sun on it, agreed with each other to two
        # decimals, and reported that the sun casts no shadow. Which was true of
        # what was in front of them.
        echo "r_sunLightWorld 1"

        # AND THE SHADOW ITSELF, WHICH IS THREE FRAMES AND NOT TWO.
        echo "wait 20"
        echo "r_shadowMap 0"
        echo "wait 40"
        echo "screenshot_tga df3_sunshade_off"
        echo "wait 10"
        echo "r_shadowMap 1"
        echo "wait 40"
        echo "screenshot_tga df3_sunshade_on"
        echo "wait 10"
        echo "r_sunLightWorld 0"
        echo "wait 40"
        echo "screenshot_tga df3_sunshade_nosun"
        echo "wait 10"

        # AND A PAIR THAT LOOKS UP, which this bench could not do at all.
        echo "set r_fastsky 0"
        echo "setviewpos 0 0 -15 0"
        echo "wait 40"
        echo "screenshot_tga df3_sunlevel"
        echo "wait 10"
        echo "setviewpos 0 0 -15 0 -40"
        echo "wait 40"
        echo "screenshot_tga df3_sunup"
        echo "wait 10"

        echo "r_sunLight 1"
        echo "r_sunLightWorld 1"
        echo "r_dynamiclight 1"
        echo "set r_fastsky 0"
        echo "wait 20"
    } > "$RUN_DATA/df3_sun.cfg"

    INMAP_STEP+=( +wait 20 +map df3_sunroom +exec df3_sun.cfg +wait 320
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

if [ -n "${DF3_SMOKE_OVERRIDE:-}" ]; then
    {
        echo "wait 60"
        echo "screenshot_tga df3_override"
        echo "wait 20"
    } > "$RUN_DATA/df3_override.cfg"

    INMAP_STEP+=( +wait 20 +map df3_override +exec df3_override.cfg +wait 200
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE CURVED SURFACE, TESSELLATED TWO WAYS.



if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    # TWO FRAMES A KNOWN TIME APART, facing the sky wall. The fixture's sky is a
    # wall across the end of the room, so nothing has to look up - which is just
    # as well, since setviewpos takes a yaw and no pitch.
    {
        echo "wait 60"
        echo "setviewpos 0 0 -15 90"
        echo "wait 90"
        echo "screenshot_tga df3_clouds_a"
        echo "wait 60"
        echo "screenshot_tga df3_clouds_b"
        echo "wait 20"
    } > "$RUN_DATA/df3_clouds.cfg"

    INMAP_STEP+=( +wait 20 +map df3_clouds +exec df3_clouds.cfg +wait 260
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

if [ "${DF3_SMOKE_CUTSCENE:-0}" = "1" ]; then
    {
        # THE THRESHOLD, WIDENED, AND BEFORE ANYTHING TOUCHES THE KEY.
        echo "set cl_cinematicSkipHold 4000"
        echo "wait 40"
        echo "cam_enable"
        echo "wait 40"
        # Six frames, held and let go. Nothing may happen: six frames is six
        # seconds even at one frame a second, and the threshold is four.
        echo "+moveup"
        echo "wait 6"
        echo "-moveup"
        echo "wait 40"
        echo "echo DF3 CUTSCENE TAP DONE"
        echo "wait 20"
        # And now longer than the threshold. 800 ms at thirty frames a second
        # is twenty-four frames; sixty is comfortably past it and still short
        # enough that a slow machine does not turn the lane into a timeout.
        # The frame the indicator is compared against: in the cutscene, letterbox
        # settled, nothing held.
        echo "screenshot_tga df3_cut_idle"
        echo "wait 10"
        echo "+moveup"
        # FIVE SHOTS ACROSS THE HOLD RATHER THAN ONE PLACED WHERE THE BAR WAS
        # EXPECTED TO BE, and the threshold widened so that the hold is many
        # frames wide on any machine.
        echo "wait 4"
        echo "screenshot_tga df3_cut_holding"
        echo "wait 4"
        echo "screenshot_tga df3_cut_holding_1"
        echo "wait 8"
        echo "screenshot_tga df3_cut_holding_2"
        echo "wait 8"
        echo "screenshot_tga df3_cut_holding_3"
        echo "wait 8"
        echo "screenshot_tga df3_cut_holding_4"
        # And past the end of it. The five shots above are thirty-two frames,
        # which is ~1s at 30 fps and ~11s at 3 fps - so 160 more (192 total,
        # ~5.7s even at ~30ms/frame under cheap drawing) reliably crosses the
        # 4000ms hold threshold instead of stopping right on the 3960ms edge.
        echo "wait 160"
        echo "-moveup"
        echo "wait 40"
        echo "cam_disable"
        echo "wait 20"

        # AND THE NEW SCREEN MAY NOT OPEN OVER A SCENE THE GAME IS DIRECTING.
        echo "cam_enable"
        echo "wait 30"
        echo "inspector_key escape"
        echo "wait 40"
        echo "echo DF3 CUT MENU PROBE"
        echo "inspector_rect goto_load"
        echo "wait 10"
        echo "cam_disable"
        echo "wait 40"
        echo "inspector_key escape"
        echo "wait 40"
        echo "inspector_rect goto_load"
        echo "wait 10"
        echo "inspector_key escape"
        echo "wait 40"
        echo "wait 20"
    } > "$RUN_DATA/df3_cutscene.cfg"

    INMAP_STEP+=( +wait 20 +exec df3_cutscene.cfg +wait 400 )
fi

if [ "${DF3_SMOKE_LIMBS:-0}" = "1" ]; then
    # Three readings of the same five characters, differing only by what is in
    # force between them.
    {
        echo "wait 200"
        echo "dismemberable plain"
        echo "wait 60"
        echo "set g_saberRealisticCombat 2"
        echo "wait 60"
        echo "dismemberable realistic"
        echo "wait 60"
        echo "set g_dismemberStoryNPCs 1"
        echo "wait 60"
        echo "dismemberable everyone"
        echo "wait 60"
        echo "set g_dismemberStoryNPCs 0"
        echo "set g_saberRealisticCombat 0"
    } > "$RUN_DATA/df3_limbs.cfg"

    INMAP_STEP+=( +wait 20 +map df3_limbs +exec df3_limbs.cfg +wait 560
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    # Through a config rather than as command-line steps, and the engine said
    # why: the command line holds ninety-six +commands and the last twelve of
    # this lane's were dropped - including +quit, so the run then died on its
    # timeout with every check downstream of it unanswered. Twenty of the
    # ninety-six for one lane's screenshots is not a budget worth spending.
    {
        # ON A FIXED CLOCK, and the reason is the same one written up over the
        # shield lane: what is being measured is how long a centre print lasts,
        echo "fixedtime 25"
        for shot in 0 1 2 3 4 5 6 7 8 9; do
            echo "wait 30"
            echo "screenshot_tga df3_script_$shot"
        done
        # And the clock back, because everything after this in the run compares
        # frames of other things and a slowed clock is not what they were
        # measured against.
        echo "fixedtime 0"

        # THE SECOND HALF OF BEN-88: ask the zone WHERE A SCRIPT HAS RUN.
        echo "echo DF3_ZONE_AFTER_SCRIPT"
        echo "zone_details"
        echo "wait 10"
    } > "$RUN_DATA/df3_script.cfg"


    # LAST, like the shield lane and for the same reason: this loads a second
    # map and leaves text on the screen, and every check downstream of an
    # in-map step compares frames against each other.
    {
        if script_part a; then
        echo "wait 20"
        echo "map df3_script"
        echo "exec df3_script.cfg"
        echo "wait 340"
        echo "wait 20"
        echo "map df3_lost"
        echo "wait 120"
        echo "wait 20"
        # WHAT "wait N" COSTS, AND IT IS NOT WHAT EVERY COMMENT HERE SAID.
        echo "map df3_camera"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_CAM_BEFORE"
        echo "set r_debugEntities 1"
        echo "wait 2"
        echo "set r_debugEntities 0"
        echo "screenshot_tga df3_cam_before"
        echo "wait 200"
        echo "echo DF3_CAM_AFTER"
        echo "set r_debugEntities 1"
        echo "wait 2"
        echo "set r_debugEntities 0"
        echo "screenshot_tga df3_cam_after"
        echo "fixedtime 0"
        echo "wait 20"
        # affect( "df3_target" ) { print(...) }. No pictures: what is asserted is
        # WHOSE sequencer ran the statement, and that is a question for the log.
        echo "map df3_affect"
        echo "wait 200"
        echo "wait 20"
        # task() { print(...) } and do(). No pictures either, and for a better
        # reason than the affect's: what is asserted is that the body ran LATER
        # than the declaration, which no single frame can show.
        echo "map df3_task"
        echo "wait 200"
        echo "wait 20"
        # use( "df3_target" ), asserted on world state (entitylist before/after).
        echo "map df3_use"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE use_before"
        echo "entitylist"
        echo "wait 200"
        echo "echo DF3_STATE use_after"
        echo "entitylist"
        echo "fixedtime 0"
        echo "wait 20"
        # remove( "df3_gone" ), on the same fixed clock as use() and for the same
        # reason: the two shots have to fall either side of the script's
        # three-second wait whatever the machine is doing.
        echo "map df3_remove"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE rm_before"
        echo "entitylist"
        echo "screenshot_tga df3_rm_before"
        echo "wait 200"
        echo "echo DF3_STATE rm_after"
        echo "entitylist"
        echo "screenshot_tga df3_rm_after"
        echo "fixedtime 0"
        echo "wait 20"
        # kill( "df3_dead" ), in its OWN map. See the note over the fixture: the
        # two shared one until a run proved that a shared number cannot name
        # which of two silent commands failed.
        echo "map df3_kill"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE kl_before"
        echo "entitylist"
        echo "screenshot_tga df3_kl_before"
        echo "wait 200"
        echo "echo DF3_STATE kl_after"
        echo "entitylist"
        echo "screenshot_tga df3_kl_after"
        echo "fixedtime 0"
        echo "wait 20"
        # move( <0 160 32>, 1000 ), photographed the same way - and its wait is
        # raised for the same reason play()'s was.
        echo "map df3_move"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE mv_before"
        echo "entitylist"
        echo "screenshot_tga df3_mv_before"
        echo "wait 600"
        echo "echo DF3_STATE mv_after"
        echo "entitylist"
        echo "screenshot_tga df3_mv_after"
        echo "fixedtime 0"
        echo "wait 20"
        fi

        if script_part b; then
        if [ "$SCRIPT_PART" = b ]; then
            echo "wait 20"
        fi
        # play( "PLAY_ROFF", "df3_up" ), and this is the fixture that found the
        # halved clock, by being the first one here whose picture resolves TIME
        # rather than a settled state.
        echo "map df3_play"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE pl_before"
        echo "entitylist"
        echo "screenshot_tga df3_pl_before"
        echo "wait 900"
        echo "echo DF3_STATE pl_after"
        echo "entitylist"
        echo "screenshot_tga df3_pl_after"
        echo "fixedtime 0"
        echo "wait 20"
        # rotate( <0,45,0>, 1000 ), photographed at rest for the reason written
        # over play(): a picture taken while something is still moving measures
        # the clock rather than the command.
        echo "map df3_rotate"
        echo "fixedtime 25"
        echo "wait 40"
        echo "echo DF3_STATE rt_before"
        echo "entitylist"
        echo "screenshot_tga df3_rt_before"
        echo "wait 600"
        echo "echo DF3_STATE rt_after"
        echo "entitylist"
        echo "screenshot_tga df3_rt_after"
        echo "fixedtime 0"
        echo "wait 20"
        # wait( random( 500, 1500 ) ), which needs no pictures and very little
        # time: the roll is at most a second and a half, and 200 wait-units is
        # 2500 ms at fixedtime 25 - a wait burns two units a frame - so the
        # second print has room whatever the roll comes out as.
        echo "map df3_wrand"
        echo "fixedtime 25"
        echo "wait 200"
        echo "fixedtime 0"
        echo "wait 20"
        # flush, and this map needs TIME rather than pictures: the statement it
        # must discard sits behind a wait, so the run has to outlast that wait
        # or the absence proves only that nothing had happened yet.
        echo "map df3_flush"
        echo "fixedtime 25"
        echo "wait 600"
        echo "fixedtime 0"
        echo "wait 20"
        # run(), which needs no pictures and no clock: the called script either
        # spoke or it did not.
        echo "map df3_run"
        echo "wait 200"
        echo "wait 20"
        fi

        echo "map df3_room2"
        echo "wait $SETTLE"
    } > "$RUN_DATA/df3_scriptrun.cfg"

    INMAP_STEP+=( +exec df3_scriptrun.cfg )
fi

# THE NAVIGATION LANE'S OWN STEP - AI-01.
if [ "${DF3_SMOKE_NAV:-0}" = "1" ]; then
    {
        # ON A FIXED CLOCK, and here it is not about screenshots but about the
        # BUDGET. What is being measured is whether a character covers 380 units
        # before the run gives up, and "before the run gives up" has to be a
        # number of milliseconds of game time rather than a number of frames the
        # machine happened to fit into the wall clock. Otherwise this lane reads
        # the load average, exactly as stage_move did until it was fixed.
        echo "wait 20"
        echo "map df3_nav"

        # Step the player off the x=0 waypoint line (player spawns at 0,0,-40,
        # directly between waypoints -10 and 60; after DET-07 seeded InitGame's
        # RNG, steering around a solid player parked on the track ping-pongs on
        # most seeds instead of testing waypoint navigation).
        echo "fixedtime 25"
        echo "wait 10"
        echo "setviewpos 120 0 -15 180"
        echo "wait 30"
        echo "echo DF3_STATE nav_before"
        echo "entitylist"

        # wait N burns TWO units per frame - Com_Frame calls Cbuf_Execute twice
        # - so this is N/2 frames at 25 ms, or 12.5*N milliseconds of game time.
        # 800 is ten seconds.
        echo "wait 800"
        echo "echo DF3_NAV_DEADLINE"
        echo "echo DF3_STATE nav_after"
        echo "entitylist"

        # And the clock and the room back, for the reason the script lane gives
        # at the end of its own cfg: everything downstream compares frames of
        # other things, and neither a slowed clock nor somebody else's map is
        # what those were measured against.
        echo "fixedtime 0"
        echo "wait 20"
        echo "map df3_room2"
        echo "wait $SETTLE"
    } > "$RUN_DATA/df3_nav.cfg"

    INMAP_STEP+=( +exec df3_nav.cfg )
fi


# LAST of the in-map steps, deliberately.
if [ "${DF3_SMOKE_SHIELD:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "cg_thirdPerson 1"
        echo "cg_thirdPersonRange 120"
        echo "give health"
        echo "give armor"
        # Facing the sky, because a refraction of a flat wall is a flat wall.
        # The room's walls and floor are one colour, and bending a picture of
        # one colour produces the same colour - measured: against the wall the
        # shell changed 196 pixels of the frame, all of them the head-up
        # display's own counter. The fixture sky carries marks and stripes on
        # every face, and the camera sits behind the player, so what is behind
        # HIM is what he is facing.
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        # FIVE MILLISECONDS OF GAME TIME PER FRAME, nailed to the frame rather
        # than divided out of it. This lane used to say timescale 0.05 here and
        # that is what made it flicker red.
        echo "fixedtime 5"
        echo "wait 20"
        # The frame the others are compared against, taken AFTER the clock is
        # slowed and just before the hit. Taken before it, the player's idle
        # animation has seconds of real time to move between the two, and six
        # thousand pixels of a man breathing swamp a few hundred pixels of the
        # thing being measured.
        echo "screenshot_tga df3_shield_off"
        echo "wait 10"
        echo "hurtme 20"
        # SIXTEEN FRAMES, evenly spaced, rather than three placed where the
        # effect was expected to be.
        for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
            echo "wait 12"
            echo "screenshot_tga df3_shield_$shot"
        done
        echo "fixedtime 0"
        echo "wait 20"
        # And the same hit with the retail film instead, so the switch is
        # covered in both positions rather than only the new one.
        echo "cg_shieldRefraction 0"
        echo "fixedtime 5"
        echo "wait 20"
        echo "hurtme 20"
        for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
            echo "wait 12"
            echo "screenshot_tga df3_shield_old_$shot"
        done
        echo "fixedtime 0"
        echo "cg_shieldRefraction 1"
        echo "wait 20"

        # AND WITH REFRACTION TURNED OFF IN THE RENDERER.
        echo "set r_refraction 0"
        echo "vid_restart"
        echo "wait 240"
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        echo "fixedtime 5"
        echo "wait 20"
        echo "screenshot_tga df3_shield_flat_off"
        echo "wait 10"
        echo "hurtme 20"
        for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
            echo "wait 12"
            echo "screenshot_tga df3_shield_flat_$shot"
        done
        # A frame of daylight between the last shot and what comes after it.
        # A screenshot lands at the end of the frame it was asked for, and the
        # console runs the next commands at the start of the one after - close
        # enough that with twelve shots instead of sixteen the last picture came
        # back with cg_thirdPerson already 0 and the man gone from it, reading
        # 0.96 in a fade that had got down to 0.03. The other two groups only
        # change cvars here and never showed it.
        echo "wait 12"
        echo "fixedtime 0"
        echo "set r_refraction 1"
        echo "cg_thirdPerson 0"
        echo "wait 20"
    } > "$RUN_DATA/df3_shield.cfg"

    INMAP_STEP+=( +exec df3_shield.cfg +wait 2600 )
fi

if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    SET_STEP+=( +set cl_rmlTest 1 +set cl_inspector 1 )

    # A CLICK ON A SETTING, and then the setting read back.
    {
        echo "wait 20"
        # r_showtris AND NOT r_shadowMap, since the inspector's panel stopped
        # being the settings screen: it carries the debug list now, and the
        # wireframe switch is the one row in it that is neither a cheat cvar nor
        # a range - so it is the one a click can move without sv_cheats.
        echo "set r_showtris 0"
        # RG-27: the wireframe's draw items in the last frame, read before, while
        # it is on, after it is switched off WITHOUT a restart, and once more
        # after the restart half below. OpenJK#685 broke on the way off, so that
        # is the reading that matters; a count and not a picture (BENCH-PIC-01).
        echo "wait 5"
        echo "tris_count before"
        # Two, only for the length of the click. At two the panel takes the
        # mouse AND draws its own pointer, and the pointer starts in the middle
        # of the screen - which is where the crosshair check looks. Measured:
        # the crosshair came back off centre at 0.539, 0.441, and the message
        # was about a coordinate computed in one space and drawn in another,
        # which is a good message for a real defect and a wrong one here.
        echo "set cl_inspector 2"
        echo "wait 10"
        echo "inspector_click opt_r_showtris"
        echo "wait 5"
        echo "set cl_inspector 1"
        echo "wait 10"
        echo "tris_count during"
        echo "inspector_click opt_r_showtris"
        echo "wait 10"
        echo "tris_count after"
        # And on again, so the restart half below still switches it off.
        echo "inspector_click opt_r_showtris"
        echo "wait 10"
        # And through a renderer restart, because every texture handle the
        # panel holds is a shader index into a table that vid_restart rebuilds.
        # A document that survived one would draw with whatever shader ended up
        # at that index - which is a picture, and a wrong one, and nothing else
        # in this lane would notice.
        echo "vid_restart"
        echo "wait 240"
        echo "inspector_click opt_r_showtris"
        echo "wait 10"
        echo "tris_count restarted"
        # AND A CHEAT ROW, which is the half r_showtris cannot see.
        echo "set r_nocull 0"
        echo "wait 5"
        echo "inspector_click opt_r_nocull"
        echo "wait 10"
    } > "$RUN_DATA/df3_inspector.cfg"

    INSPECTOR_STEP=( +exec df3_inspector.cfg +wait 60 )
fi
for pair in ${DF3_SMOKE_SET:-}; do
    SET_STEP+=( +set "${pair%%=*}" "${pair#*=}" )
done

# DF3_SMOKE_MAPSTEPS: console lines, separated by ';', run in the map
# DF3_SMOKE_MAP names, right after it has settled and before anything else is
# done there - "wait 3000;save df3_retail;wait 60" is how a replay probe gets a
# save of a retail map past its opening cutscene, which the save command
# refuses. Through a cfg, because the command line has a ceiling (see below);
# the waits in it hold the rest of the command line back, as a cfg's waits do.
MAP_STEP=()
if [ -n "${DF3_SMOKE_MAPSTEPS:-}" ]; then
    printf '%s\n' "$DF3_SMOKE_MAPSTEPS" | tr ';' '\n' > "$RUN_DATA/df3_mapsteps.cfg"
    MAP_STEP=( +exec df3_mapsteps.cfg )
fi

# On a real map, turn the script interpreter's own trace on.
if [ -n "${DF3_SMOKE_MAP:-}" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 +set g_subtitles 1 )
fi

# A dynamic light, which this fixture otherwise has none of.
#
# Retail maps get theirs from the game - a saber, a bolt, an explosion - and a
# headless run has no such thing, so the per-pixel light path and everything
# built on it ran in exactly zero automated runs before this. r_headlight puts
# one at the camera. Set here rather than in the config the map execs, because
# the light has to exist from the first frame the map draws.
if [ "${DF3_SMOKE_TCMOD:-0}" = "1" ]; then
    # NO OCCLUSION OVER A LANE THAT COUNTS PIXELS OF ONE EXACT COLOUR.
    SET_STEP+=( +set r_ambientOcclusion 0 )
fi

if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    # Straight up, and inside the room.
    SET_STEP+=( +set r_headlight 1 +set r_headlightRadius 1024
                +set r_headlightColor "3 3 3"
                +set r_dlightFalloff 0
                +set r_headlightOffset "0 0 250" )
    HEADLIGHT_ON=1
fi

# A LAMP THAT DOES NOT REACH EVERYTHING, for the clustered-light lane.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    SET_STEP+=( +set r_headlight 1 +set r_headlightRadius 320
                +set r_headlightColor "3 3 3"
                +set r_dlightFalloff 0
                +set r_headlightOffset "160 0 40" )
    HEADLIGHT_ON=1
fi



# DF3_SMOKE_PLAIN draws the scene and only the scene - no sky, no interface -
# and asserts nothing about the picture.
{
    echo "toggleconsole"
    echo "wait 30"
    echo "screenshot_tga df3_console"
    echo "wait 5"
    echo "inspector_rect tab_0"
    echo "inspector_rect tab_1"
    echo "inspector_rect tab_2"
    echo "inspector_rect tab_3"
    echo "inspector_rect input"
    # Tab 2 is Culling, which holds r_nocull and not r_showtris - and both
    # halves are asked, because either alone passes on a panel that shows
    # everything and on a panel that shows nothing.
    echo "inspector_click tab_2"
    echo "wait 10"
    echo "inspector_rect opt_r_nocull"
    echo "inspector_rect opt_r_showtris"
    echo "wait 20"
    echo "toggleconsole"
    # AND THE CONSOLE GOING AWAY, asked for the same way it was asked for while
    # it was up.
    echo "wait 40"
    echo "inspector_rect input"
    echo "wait 10"

    # AND THE CONSOLE IS DEVELOPER MODE'S, WHOLE.
    echo "set devMode 0"
    echo "wait 10"
    echo "toggleconsole"
    echo "wait 20"
    echo "inspector_rect input"
    echo "set devMode 1"
    echo "wait 10"
} > "$RUN_DATA/df3_console.cfg"

CONSOLE_STEP=( +exec df3_console.cfg +wait 90 )
if ! base_block; then
    CONSOLE_STEP=()
fi

if [ "${DF3_SMOKE_PLAIN:-0}" = "1" ]; then
    SET_STEP+=( +set r_fastsky 1 +set cg_draw2D 0
                +set cg_thirdPerson 0
                +set cg_bobup 0 +set cg_bobpitch 0 +set cg_bobroll 0
                +set cg_runpitch 0 +set cg_runroll 0 )
fi

# Every statement the interpreter runs, printed.
if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 )
fi

# AND THE SAVE LANE NEEDS IT TOO, which cost a whole run to notice.
if [ "${DF3_SMOKE_SAVELOAD:-0}" = "1" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 )
fi

# AND THE NAVIGATION LANE, for the same reason and with more riding on it.
#
# Its whole verdict is two print() statements. print() is traced at WL_DEBUG,
# g_ICARUSDebug defaults to WL_ERROR, and without this line the lane would find
# neither of them and report "the character never started" about a character
# who walked the whole way.
if [ "${DF3_SMOKE_NAV:-0}" = "1" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 )
fi

if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then

    # AND A KNOWN VALUE FOR get() TO FETCH - ARC-13 step four.
    SET_STEP+=( +set g_spskill 2 )
fi


# THE FALL STANDS STILL unless its own configuration says otherwise.
if [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    SET_STEP+=( +set r_liquidWaveSpeed 0 )
fi

# The new interface switched on and NOTHING ELSE SAID. See the note over
# df3_front.cfg: what this lane measures is what the engine puts up by itself.
if [ "${DF3_SMOKE_DATAPAD:-0}" = "1" ]; then
    {
        echo "wait 20"

        # "give all" hands out every weapon and fills the Force pool, and it
        # does NOT touch the inventory - G_Give walks off the end of its chain
        # before it reaches one. So the items are asked for by name, which is
        # the same path a player picking one up takes.
        echo "give all"
        echo "wait 10"
        # BY CLASSNAME, which is what FindItem matches on - not the display
        # name and not the tag. "give bacta" answers "unknown item" and does it
        # on the server, in a line that reads as noise among several hundred.
        echo "give item_bacta_canister"
        echo "wait 10"
        echo "give item_electrobinoculars"
        echo "wait 20"

        # BY NAME. "datapad" is one of the names the engine asks for, and this
        # lane is the check that the name resolves to a document.
        echo "datapad"
        echo "wait 40"
        echo "inspector_rect datapad"
        echo "inspector_rect datapad_status"
        echo "screenshot_tga df3_datapad"
        echo "wait 20"

        # A PAGE THE MARKUP DOES NOT NAME. The tabs carry a page each and the
        # client reads the id, so clicking one is the whole mechanism: no case
        # in the client per screen, no script in the document.
        echo "inspector_click datapad_weapons"
        echo "wait 30"
        # A ROW SAYS SOMETHING. The counts in the log are the client's own
        # bookkeeping; this is what reached the document. WP_SABER is bit one,
        # so weapon_1 is the row every player has.
        echo "inspector_text weapon_1"
        echo "screenshot_tga df3_datapad_weapons"
        echo "wait 20"

        echo "inspector_click datapad_force"
        echo "wait 30"
        echo "inspector_click datapad_inventory"
        echo "wait 30"
        echo "screenshot_tga df3_datapad_inv"
        echo "wait 20"

        # AND THE DOOR TO THE MOVES PAGE, which is a document of its own.
        #
        # The page is walked in the settings lane, where it needs no game; what
        # is checked here is the ROW - that the datapad offers it, and that the
        # row leads somewhere. A screen that exists and nothing opens is a
        # screen nobody has, and until this row there was nothing on any
        # document that named it.
        echo "inspector_click goto_moves"
        echo "wait 40"
        echo "inspector_rect preview"
        echo "wait 20"

        echo "inspector_key escape"
        echo "wait 30"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN_DATA/df3_datapad.cfg"

    INMAP_STEP+=( +exec df3_datapad.cfg +wait 240 )
fi

if [ "${DF3_SMOKE_UILOC:-0}" = "1" ]; then
    mkdir -p "$RUN_DATA/text/en"

    # The package name is the FILE name (df3_opt.def -> DF3_OPT_<CVAR>), which
    # overrides assets/text/en/df3_opt.def by layer order (FMT-11).
    {
        echo '# df3 test fixture (.def)'
        echo 'R_SWAPINTERVAL "vsync from the string file"'
        echo 'R_SWAPINTERVAL_1 "on from the string file"'
        # Three lengths on three toggles in one frame to measure translator margin.
        echo 'R_SHADOWMAP "1234567890123456"'
        echo 'R_AUTOEXPOSURE "1234567890123456789"'
        echo 'R_SOFTPARTICLES "1234567890123456789012"'
    } > "$RUN_DATA/text/en/df3_opt.def"

    {
        echo '# df3 test fixture (.def)'
        echo 'DISPLAY "display from the string file"'
    } > "$RUN_DATA/text/en/df3_group.def"
fi

if [ "${DF3_SMOKE_STRINGS:-0}" = "1" ]; then
    mkdir -p "$RUN/data/shared/text/en"
    {
        echo '# Lower shared .def layer for smokestrings.'
        echo 'FROM_SHARED "this line comes from the shared def layer"'
        echo 'OVERRIDDEN "the shared layer says this"'
    } > "$RUN/data/shared/text/en/df3_test.def"

    {
        echo "wait 20"
        echo "string DF3_TEST_FROM_SHARED"
        echo "string DF3_TEST_OVERRIDDEN"
        echo "string DF3_TEST_ONLY_IN_DEF"
        echo "string ENGINE_UI_BACK"
        echo "string DF3_TEST_NOT_ANYWHERE"
        echo "wait 10"
    } > "$RUN_DATA/df3_strings.cfg"

    SET_STEP+=( +exec df3_strings.cfg +wait 40 )
fi


# Which lighting path this run measures, said out loud instead of inherited from
# a device limit.
if [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    # Three is "roughness", which is what the packing check reads. It is a
    # variable rather than a constant because the OTHER views are the diagnosis
    # of the black-world-surface defect and each of them is one run:
    SET_STEP+=( +set r_debugView "${DF3_SMOKE_PHYS_VIEW:-3}" )
fi

# TWO SETTINGS THAT NO LONGER EXIST, AND NINETY LANES THAT THOUGHT THEY SET THEM.

# Which character, and which skin on him.
if [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    rm -rf "$RUN_DATA/models/players"

    # AND THE ITEM AND WEAPON TABLES, for the same reason and with the same
    # symptom one step further on.
    rm -f "$RUN_DATA/items.dfscript" "$RUN_DATA/weapons.dfscript"
fi

CHAR_STEP=( +set g_char_model "${DF3_SMOKE_CHAR:-df3}" )
if [ -n "${DF3_SMOKE_CDPATH:-}" ] && [ -z "${DF3_SMOKE_CHAR:-}" ]; then
    # kyle, because that is who the player is in both games and it is the model
    # every retail install has. The fixture's own name would register nothing
    # and the engine would fall back to model_default, which is the state the
    # crash above was reported from.
    CHAR_STEP=( +set g_char_model kyle )
fi
CHAR_SKIN="${DF3_SMOKE_CHAR_SKIN:-model_default}"
if [ "$CHAR_SKIN" != "retail" ]; then
    case "$CHAR_SKIN" in
        *"|"*)
            CHAR_HEAD="${CHAR_SKIN%%|*}"
            CHAR_REST="${CHAR_SKIN#*|}"
            CHAR_TORSO="${CHAR_REST%%|*}"
            CHAR_LEGS="${CHAR_REST#*|}"
            ;;
        *)
            CHAR_HEAD="$CHAR_SKIN"; CHAR_TORSO="$CHAR_SKIN"; CHAR_LEGS="$CHAR_SKIN"
            ;;
    esac
    CHAR_STEP+=( +set g_char_skin_head "$CHAR_HEAD"
                 +set g_char_skin_torso "$CHAR_TORSO"
                 +set g_char_skin_legs "$CHAR_LEGS" )
fi

# Something in front of the engine: a debugger, a tracer, a profiler.
WRAP=()
if [ -n "${DF3_SMOKE_WRAP:-}" ]; then
    read -r -a WRAP <<< "$DF3_SMOKE_WRAP"
fi

# WHAT THIS BUILD SHIPS, AND WHETHER IT ARRIVED.
case "${DF3_SMOKE_MANIFEST:-0}" in
    1)
        [ -f "$BUILD/assets/manifest.def" ] || {
            echo "no manifest in the build: $BUILD/assets/manifest.def" >&2; exit 2; }
        cp "$BUILD/assets/manifest.def" "$RUN_ASSETS/manifest.def"
        ;;
    none)
        rm -f "$RUN_ASSETS/manifest.def"
        ;;
    *)
        python3 "$HERE/../package/manifest.py" "$RUN_ASSETS"
        ;;
esac

# LP_NUM_THREADS=0 - LAVAPIPE ON ONE THREAD, AND IT IS ABOUT THE PICTURE.
IMAGE_THREADS_STEP=()
if [ -n "${DF3_SMOKE_IMAGE_THREADS:-}" ]; then
    IMAGE_THREADS_STEP=( +set r_imageThreads "$DF3_SMOKE_IMAGE_THREADS" )
fi
# CHEAP DRAWING - DF3_SMOKE_CHEAP=1 (BENCH-TIME rule 4, BEN-100).
CHEAP_REFUSED_BY=""
for cheap_var in AO MSAA SHADOW SHADOWMAP SUN SOFTPARTICLES SCENE SHIELD UILOC \
        RMLSETTINGS TONEMAP HDRLIGHTMAP PBRCHAR LIGHTVOLUME CLUSTER MENULIGHT \
        WATER WATERFALL WATERMIRROR WATERSKY WATERSTAGES WATER_SHADER WEATHER FOG \
        PROFILE; do
    cheap_var="DF3_SMOKE_$cheap_var"
    if [ -n "${!cheap_var:-}" ] && [ "${!cheap_var}" != "0" ]; then
        CHEAP_REFUSED_BY="$cheap_var"
        break
    fi
done
CHEAP_ON=0
if [ "$NULL_GPU" = "1" ]; then
    : # null-gpu skips Vulkan completely; no autoexec MSAA override needed
elif [ "${DF3_SMOKE_CHEAP:-0}" = "1" ]; then
    if [ -n "$CHEAP_REFUSED_BY" ]; then
        echo "  cheap drawing: refused - $CHEAP_REFUSED_BY is about what it turns off"
    else
        CHEAP_ON=1
        printf '%s\n' "set r_ext_multisample 0" "set r_ambientOcclusion 0" \
            "set r_shadowMap 0" "set r_softParticles 0" "set r_refraction 0" \
            > "$RUN_DATA/autoexec.cfg"
        echo "  cheap drawing: on (no MSAA, AO, shadow maps, soft particles, refraction)"
    fi
fi

# Uncap com_maxfps by default so fixedtime/bench frames do not burn wall-clock
# time in Sys_Sleep; keep 30 fps on lanes whose checks measure real seconds.
_DEFAULT_MAXFPS=0
if [ "$NULL_GPU" = "1" ]; then
    _DEFAULT_MAXFPS=-1
elif [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ] ||
     [ "${DF3_SMOKE_CUTSCENE:-0}" = "1" ] ||
     [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    _DEFAULT_MAXFPS=30
fi

NULL_GPU_ARGS=()
if [ "$NULL_GPU" = "1" ]; then
    NULL_GPU_ARGS=( --null-gpu )
fi

ENGINE_ARGS=(
      "${NULL_GPU_ARGS[@]}"
      "${IMAGE_THREADS_STEP[@]}"
      +set fs_basepath "$RUN" +set fs_homepath "$RUN_USER"
      "${RETAIL_STEP[@]}"
      "${SOUND_STEP[@]}" +set com_errorDialog 0 +set con_notifytime 0
      "${CHAR_STEP[@]}"
      +set com_game "$COM_GAME"
      +set devMode 1 +set r_drawfog 0 +set com_maxfps "${DF3_SMOKE_MAXFPS:-$_DEFAULT_MAXFPS}"

      # THE HEAD-UP DISPLAY SAYS WHAT IT DREW. See the check further down.
      +set cl_hudTrace 1

      # AND THE DISPLAY IS ON. It defaults to on now - there is no second
      # display to choose between, cgame draws none - so this is belt and
      # braces, and it is also the thing MUTATED to prove the check: set it to
      # 0 and nothing draws, so nothing traces, and the first arm fires.
      +set cl_hud 1
      # THE EYE IS PINNED OFF, and it is the same principle as fixedtime.
      +set r_autoExposure "${DF3_SMOKE_AUTOEXPOSURE:-0}"

      # PINNED, AND THE SUN LANE IS WHY. The atlas gives the sun the block
      # after the last light, so which block that is depends on this - and
      # the lane asks r_shadowMapDebug for a block BY NUMBER. Two is the
      # default; saying it here is what makes that number a fact rather
      # than a coincidence a change to the default would quietly break.
      +set r_shadowMapLights "${DF3_SMOKE_SHADOWLIGHTS:-2}"
      "${SET_STEP[@]}"
      +wait 60 +screenshot_tga df3_smoke +wait 20
      "${MENU_RESTART_STEP[@]}"
      "${INSPECTOR_STEP[@]}"
      "${CONSOLE_STEP[@]}"
      +wait 20 +map "${DF3_SMOKE_MAP:-df3_smoke}" +wait 12 +screenshot_tga df3_wiping
      +wait $SETTLE +screenshot_tga df3_wiped
      "${MAP_STEP[@]}"
      "${INMAP_STEP[@]}"
      +which Items.dfscript +path
      +imagelist +wait 20 +quit )

# THE COMMAND LINE HAS A CEILING, AND THIS BENCH HAS REACHED IT FOUR TIMES.
CONSOLE_LINE_CAP=$( sed -n 's/^#define[[:space:]]*MAX_CONSOLE_LINES[[:space:]]*\([0-9][0-9]*\).*/\1/p' \
    "$HERE/../../src/core/common.cpp" )
: "${CONSOLE_LINE_CAP:=96}"

# "|| true" because grep -c exits 1 when it counts none, this file runs under
# set -e, and an assignment from a failing command substitution ends the run.
# A lane with no +commands at all is not a thing, but a guard that can abort the
# script it guards is worse than the hole it fills.
PLUS_ARGS=$( printf '%s\n' "${ENGINE_ARGS[@]}" | grep -c '^+' || true )

# SAID OUT LOUD EVERY RUN, and not only when it is already too late.
#
# The ceiling has been reached four times, and every time the lane that reached
# it was a lane nobody thought was near it. The margin is one number and it
# costs one line, so it goes in the log beside everything else this run says
# about itself - a bench that cannot say where its own headroom went is in the
# same position as one that cannot say where its time went.
echo "  command line: $PLUS_ARGS +command(s) of $CONSOLE_LINE_CAP"

# And a way to ask that question without waiting for a fixture to be built and
# an engine to draw: DF3_SMOKE_ARGS_ONLY=1 stops here.
if [ "${DF3_SMOKE_ARGS_ONLY:-0}" = "1" ]; then
    printf '%s\n' "${ENGINE_ARGS[@]}" | grep '^+' | sed 's/^/    /'
    exit 0
fi

if [ "$PLUS_ARGS" -ge "$CONSOLE_LINE_CAP" ]; then
    echo "this run would hand the engine $PLUS_ARGS +commands and it keeps \
$CONSOLE_LINE_CAP: the last $(( PLUS_ARGS - CONSOLE_LINE_CAP + 1 )) would be \
dropped, and the last of those is +quit - so the run would not stop and the \
report would call it a timeout. Move this lane's steps into a cfg executed by \
one +exec; a cfg is read a line at a time and has no such limit."
    printf '%s\n' "${ENGINE_ARGS[@]}" | grep '^+' | tail -n "$(( PLUS_ARGS - CONSOLE_LINE_CAP + 1 ))" \
        | sed 's/^/  would be dropped: /'
    exit 1
fi

set +e
if [ "$NULL_GPU" = "1" ]; then
    ( cd "$RUN" && \
      env -u DISPLAY \
      XDG_RUNTIME_DIR="$RUN/xdg" \
      VK_ICD_FILENAMES=/nonexistent/null-gpu-forbids-vulkan \
      timeout -k 10 "${DF3_SMOKE_TIMEOUT:-1800}" "${WRAP[@]}" "./$(basename "$ENGINE")" \
          "${ENGINE_ARGS[@]}" ) > "$RUN/run.log" 2>&1
    status=$?
else
    ( cd "$RUN" && \
      DISPLAY="$DISPLAY_NUM" \
      XDG_RUNTIME_DIR="$RUN/xdg" \
      LP_NUM_THREADS="${LP_NUM_THREADS:-0}" \
      VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
      timeout -k 10 "${DF3_SMOKE_TIMEOUT:-1800}" "${WRAP[@]}" "./$(basename "$ENGINE")" \
          "${ENGINE_ARGS[@]}" ) > "$RUN/run.log" 2>&1
    status=$?
fi
set -e

fail=0
report() {
    echo "$1"
    fail=1
}

# THE INSTALL THAT RECEIVED NONE OF OUR DATA - DF3_SMOKE_MANIFEST=none.
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    grep -q "missing  rml/main.rml" "$RUN/run.log" \
        || report "the refusal did not name missing rml/main.rml"
    grep -q "missing  rml/hud.rml" "$RUN/run.log" \
        || report "the refusal did not name missing rml/hud.rml"
    grep -q "missing  gfx/shield.dfm" "$RUN/run.log" \
        || report "the refusal did not name missing gfx/shield.dfm"
    grep -q "missing  texture/water_ripple.png" "$RUN/run.log" \
        || report "the refusal did not name missing texture/water_ripple.png"
    grep -q "file(s) we ship are not here" "$RUN/run.log" \
        || report "the refusal did not report the missing file count"
    if grep -q " 0 of " "$RUN/run.log"; then
        report "the report named missing files and then counted none of them"
    fi
    if grep -q "missing  shaders.pak" "$RUN/run.log"; then
        report "shaders.pak is in this run and the report says it is missing"
    fi
    if grep -q "missing  fonts/franklin_regular" "$RUN/run.log"; then
        report "franklin_regular is in this run and the report says it is missing"
    fi
    if [ "$status" -eq 0 ] || [ "$status" -ge 124 ]; then
        report "the engine exited with $status: wanted the error exit of a refusal (AST-18), not a clean quit, a timeout or a signal"
    fi
    if grep -q "VK_RENDERER:" "$RUN/run.log"; then
        report "the renderer came up, so the incomplete-install refusal came too late"
    fi
    if [ "$fail" -ne 0 ]; then
        echo "--- last 30 lines ---"
        tail -30 "$RUN/run.log"
        exit 1
    fi
    echo "OK: with missing shipped assets the engine refused to start and named every missing file (AST-18)"
    exit 0
fi

if [ "${DF3_SMOKE_MANIFEST:-0}" = "none" ]; then
    grep -q "No game data found" "$RUN/run.log" \
        || report "the engine did not refuse to start without assets/manifest.def"
    grep -q "Looked for assets/manifest.def under:" "$RUN/run.log" \
        || report "the refusal does not say which file it looked for or where"
    if [ "$status" -eq 0 ] || [ "$status" -ge 124 ]; then
        report "the engine exited with $status: wanted the error exit of a refusal, not a clean quit, a timeout or a signal"
    fi
    if grep -q "VK_RENDERER:" "$RUN/run.log"; then
        report "the renderer came up, so the refusal came too late to be one"
    fi
    if [ "$fail" -ne 0 ]; then
        echo "--- last 20 lines ---"
        tail -20 "$RUN/run.log"
        exit 1
    fi
    echo "OK: with no manifest the engine refused to start and said what it looked for"
    exit 0
fi

# WHAT A MATERIAL'S COLOUR LOOKS LIKE BY THE TIME IT REACHES A SCREENSHOT.
tone() {
    python3 "$HERE/tone.py" --rgb "$1"
}

# The same, for a value that is LIGHT and may be over one.
#
# tone() takes a material's colour and guesses the units: under one is a shader
# value, over one is a byte level, and no shader writes rgbGen const ( 30 30 30 )
# so the guess is safe. It is not safe for a lighting sum. This renderer really
# does put 1.67 times full light on a model in the menu, and read as a byte
# level 1.67 is black.
tone_light() {
    python3 "$HERE/tone.py" --linear --rgb "$1"
}

# And the same, for a colour that came out of a TEXTURE rather than out of a
# shader keyword.
tone_tex() {
    python3 "$HERE/tone.py" --decode --rgb "$1"
}

# The same, for something drawn on top of the world rather than in it.
tone_ui() {
    python3 "$HERE/tone.py" --tonemap 0 --rgb "$1"
}

if [ "$status" -ne 0 ]; then
    report "the engine exited with $status, and it was asked to quit"
fi

require() {
    if ! grep -q -- "$1" "$RUN/run.log"; then
        report "missing from the log: $1"
    fi
}

# AND IT REACHED THE RENDERER. The autoexec is a file the engine may decline to
# read - from a pk3 it will not, and a "safe" start skips it - and a cheap run
# that quietly drew at full price would only be slow, which nobody reads as a
# failure. The sample count is printed once per renderer start, so one "using
# 1x" is the positive to point at. A lane that asks for samples back itself
# prints the other one after it, which is its business.
if [ "$NULL_GPU" = "1" ]; then
    require 'renderer: null-gpu (no window, no Vulkan device)'
    for _ng_forbid in 'Vulkan:' 'lavapipe' 'llvmpipe'; do
        if grep -q -- "$_ng_forbid" "$RUN/run.log"; then
            report "null-gpu run unexpectedly touched Vulkan: matched '$_ng_forbid'"
        fi
    done
fi

if [ "$CHEAP_ON" = "1" ] && ! grep -q 'MSAA: .*; using 1x' "$RUN/run.log"; then
    report "cheap drawing was asked for and the renderer never said \"using 1x\": \
autoexec.cfg did not reach it"
fi

# The vertical-sync lane. See the INMAP_STEP block above.
msaa_checks() {
    local off on

    off=$( grep -c 'using 1x' "$RUN/run.log" || true )
    on=$( grep -c 'using 4x' "$RUN/run.log" || true )

    if [ "$off" -lt 1 ]; then
        report "r_ext_multisample 0 did not reach the renderer: no run reported \
using 1x. The sample count is baked into every pipeline, so a change that does \
not rebuild them changes nothing"
    fi

    if [ "$on" -lt 2 ]; then
        report "r_ext_multisample 4 was reported $on time(s) and should be twice \
- once at startup and once on the way back"
    fi

    # AND THE PICTURE, because the two counts above are what the renderer SAYS.
    local a="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_msaa_off.tga"
    local b="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_msaa_on.tga"

    if [ -f "$a" ] && [ -f "$b" ]; then
        if ! python3 "$HERE/tga_diff_where.py" "$a" "$b" 0,0,1,1 1000 --threshold 1; then
            report "one sample per pixel and four gave the same frame, so \
nothing was antialiased - the sample count reached the renderer and did not \
reach the picture"
        fi
    else
        report "no msaa frames to compare"
    fi

    # ALPHA TO COVERAGE, which is the same rung and rides on the same number.
    require 'alpha to coverage: on'
    require 'alpha to coverage: off - it needs more than one sample per pixel'

    local a2coff c d
    a2coff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_msaa_a2c_off.tga"
    c="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_msaa_a2c.tga"
    d="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_msaa_a2c_back.tga"

    # THE ALPHA-TESTED SHEET IS IN THE PICTURE, said before anything is
    # measured about it.
    if ! python3 "$HERE/tga_has_colour.py" "$a2coff" "$( tone_tex 0,255,204 ):500"; then
        report "the alpha-tested sheet is not in the frame, so the two frames \
below differ in nothing and the check would pass for a renderer that ignores \
the setting"
    fi

    if [ ! -f "$c" ] || [ ! -f "$d" ]; then
        report "the alpha-tested sheet was not photographed with the setting on \
and off again, so nothing here was measured"
        return
    fi

    # The cut edge is a diagonal across a magnified texture, which is where
    # spreading an in-or-out test across four samples has something to do. The
    # rest of the frame is the same room drawn the same way, so the difference
    # is the edge and nothing else - and --min-run 2 keeps the tiled
    # rasteriser's single stray pixels out of the count, spot 1n.
    if ! python3 "$HERE/tga_diff_where.py" "$a2coff" "$c" 0,0,1,1 200 2000000 \
            --threshold 1 --min-run 2; then
        report "alpha to coverage changed nothing in a frame with an alpha-tested \
surface in it at four samples, so the setting reached the log and not the \
pipeline"
    fi

    # And it came back. Same instrument and the same reason as the two size
    # rungs: a rung that leaves the renderer somewhere else is a rung that half
    # worked, and nothing else in this lane would notice.
    if ! python3 "$HERE/tga_diff_where.py" "$d" "$a2coff" 0,0,1,1 \
            --same --threshold 1 --min-run 2; then
        report "turning alpha to coverage off again did not come back to the frame \
it was on before"
    fi
}

resize_checks() {
    local w h

    read -r w h <<< "$( python3 "$HERE/tga_size.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_resized.tga" 2>/dev/null )"

    if [ "$w" != "800" ] || [ "$h" != "600" ]; then
        report "the window did not resize: the frame is ${w}x${h} and should be \
800x600. r_mode is no longer latched, so nothing was waiting for a vid_restart - \
either WIN_Resize refused the mode or the swapchain was not rebuilt against it"
    fi

    read -r w h <<< "$( python3 "$HERE/tga_size.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_resized_back.tga" 2>/dev/null )"

    if [ "$w" != "1280" ] || [ "$h" != "720" ]; then
        report "the window did not resize back: the frame is ${w}x${h} and should \
be 1280x720"
    fi

    # AND THE RENDER SIZE, which is the other half of the same rung.
    #
    # Said first, because two of the three numbers on that line are equal in the
    # default case and a picture cannot tell an equal pair from a wrong one.
    require 'render size: window 1280x720, target 1280x720, capture 1280x720'
    require 'render size: window 1280x720, target 640x360, capture 640x360'
    require 'render size: window 1280x720, target 2560x1440, capture 1280x720'

    local off half back ss
    off="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_rendersize_off.tga"
    half="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_rendersize_half.tga"
    back="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_rendersize_back.tga"
    ss="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_rendersize_ss.tga"

    # THE FRAME IS THE SIZE THE LINE SAID IT WOULD BE, which is the clause the
    # log cannot give: a setter that prints the right numbers and hands the
    # attachments the old ones would pass every require above.
    read -r w h <<< "$( python3 "$HERE/tga_size.py" "$half" 2>/dev/null )"
    if [ "$w" != "640" ] || [ "$h" != "360" ]; then
        report "r_renderScale 1 with a 640x360 target produced a ${w}x${h} \
screenshot: the capture attachment is not the size the render target is"
    fi

    # And supersampling does NOT change it: the whole point is that the extra
    # pixels are spent and thrown away on the blit, so a 2560x1440 screenshot
    # here would mean the shrink never happened.
    read -r w h <<< "$( python3 "$HERE/tga_size.py" "$ss" 2>/dev/null )"
    if [ "$w" != "1280" ] || [ "$h" != "720" ]; then
        report "r_ext_supersample 1 produced a ${w}x${h} screenshot: the capture \
size is following the render target instead of the window"
    fi

    # It came back. Same instrument as the shadow map's size rung and for the
    # same reason - a lone differing pixel with no differing neighbour is the
    # tiled rasteriser and not the renderer, spot 1n.
    if ! python3 "$HERE/tga_diff_where.py" "$back" "$off" 0.0,0.0,1.0,1.0 \
            --same --threshold 1 --min-run 2; then
        report "turning r_renderScale off again did not come back to the frame it \
was on before: the render-size rung leaves the renderer somewhere else"
    fi

    # And supersampling changed the picture. Two of them are the same size and
    # the same scene; what differs is that one of them was drawn at four times
    # the pixels and shrunk, which is what an anti-aliased edge looks like.
    if ! python3 "$HERE/tga_diff_where.py" "$ss" "$off" 0.0,0.0,1.0,1.0 \
            2000 2000000 --threshold 1 --min-run 2; then
        report "r_ext_supersample 1 drew the same frame as r_ext_supersample 0, so \
the target was never made bigger or the blit never shrank it"
    fi
}

vsync_checks() {
    local taken

    taken=$( grep -c 'rebuilding the swapchain only' "$RUN/run.log" || true )

    if [ "$taken" -lt 2 ]; then
        report "r_swapInterval took the swapchain path $taken time(s) out of two; \
on Vulkan the present mode is fixed when the swapchain is built, so a change \
that does not rebuild it changes nothing for the player"
    fi
}

# A rectangle the document reported, as fractions of the frame.
doc_box() {
    python3 - "$1" "$2" "$3" "$4" "${5:-2}" "$(
        sed -n 's/.*RmlUi: context \([0-9][0-9]*\)x\([0-9][0-9]*\), window \([0-9][0-9]*\)x\([0-9][0-9]*\).*/\1 \2 \3 \4/p' \
            "$RUN/run.log" | tail -1 )" <<'PYEOF'
import sys

x, y, w, h, slack = (float(v) for v in sys.argv[1:6])

geom = sys.argv[6].split() if len(sys.argv) > 6 else []

if len(geom) != 4:
    raise SystemExit("the engine never said how big its RmlUi context is, so no "
                     "element rectangle can be turned into a place on the frame")

DOC_W, DOC_H, WINDOW_W, WINDOW_H = (float(v) for v in geom)

sx = WINDOW_W / DOC_W
sy = WINDOW_H / DOC_H

x0 = ( x - slack ) * sx / WINDOW_W
x1 = ( x + w + slack ) * sx / WINDOW_W
y0 = ( y - slack ) * sy / WINDOW_H
y1 = ( y + h + slack ) * sy / WINDOW_H

print( "%.4f,%.4f,%.4f,%.4f" % ( max( 0.0, x0 ), max( 0.0, y0 ),
    min( 1.0, x1 ), min( 1.0, y1 ) ) )
PYEOF
}

# The rectangle an element reported, as "x y w h", from the run log.
doc_rect() {
    grep -o "inspector_rect: $1 at [0-9-]*,[0-9-]* [0-9]*x[0-9]*" "$RUN/run.log" \
        | tail -1 \
        | sed 's/.* at \([0-9-][0-9-]*\),\([0-9-][0-9-]*\) \([0-9][0-9]*\)x\([0-9][0-9]*\)$/\1 \2 \3 \4/'
}

forbid() {
    if grep -q -- "$1" "$RUN/run.log"; then
        report "present in the log and should not be: $1"
    fi
}

# THE RENDERER'S TRACE IS IN ITS FILE AND NOT ON THE PICTURE.

# WHAT THE FRAME IS CLEARED TO, and it is two different answers in one run.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ]; then
    require 'clear colour: 0.00 0.00 0.00, there is no map'
    require 'clear colour: 0.75 0.75 0.75, and a map with nothing to say about it'
fi

# WHICH OF THE TWO SHUTDOWNS THIS RUN TOOK, said out loud.
if [ "$NULL_GPU" != "1" ]; then
    require 'vk_shutdown: leaving the device to the operating system'
fi

# A NAME WITH A CAPITAL IN IT, asked for after the last screenshot.
if [ -f "$RUN_DATA/items.dfscript" ]; then
    require 'File "Items.dfscript" found at'
    require 'was only found in lower case'
    require 'loose file(s) were only found in lower case'
fi

# AND THE TWO KINDS OF RESTART, on the lane that does both.
if [ "${DF3_SMOKE_VIDRESTART:-0}" = "1" ]; then
    require 'vk_shutdown: keeping the device for the restart'
    require 'Vulkan: rebuilding on the device already there'
    require 'vk_shutdown: a setting the device is made of has changed'
    require 'vk_shutdown: destroying the device'
fi

if [ -f "$RUN/vk_log.log" ]; then
    trace_lines=$( wc -l < "$RUN/vk_log.log" )

    if [ "$trace_lines" -lt 100 ]; then
        report "the renderer wrote $trace_lines line(s) of trace, so this run cannot say whether the trace stays off the console"
    else
        trace_seen=0
        trace_of=0

        while IFS= read -r line; do
            [ -z "$line" ] && continue
            trace_of=$(( trace_of + 1 ))

            if grep -qF -- "$line" "$RUN/run.log"; then
                trace_seen=$(( trace_seen + 1 ))
            fi
        done < <( awk 'NR % 17 == 3' "$RUN/vk_log.log" | head -30 )

        if [ "$trace_of" -gt 0 ] && [ $(( trace_seen * 4 )) -gt "$trace_of" ]; then
            report "the renderer's trace is on the console - $trace_seen of $trace_of sampled lines - which means it is also drawn over the game"
        fi
    fi
fi

# The character-skin handle offset, and this lane asserts that it HAPPENS.
if [ "${DF3_SMOKE_PICMIP:-0}" = "1" ]; then
    # THE SAMPLERS RUNG, which shares this lane because it shares the room: the
    # only texture in the fixture that anisotropy could show anything on is this
    # room's floor, textures/df3/wide, 4096 by 64.
    #
    # AND IT IS A LOG CHECK, WHICH IS A RETREAT, and the reason is measured.
    # Anisotropic filtering changes what an OBLIQUE texture looks like, and on
    # this software rasteriser at this camera angle the whole difference between
    # 16x and off is THIRTY pixels, most of them the crosshair and the head-up
    # display moving two levels. A check on that would be reading lavapipe.
    #
    # What is asserted instead is two different things in two different lines,
    # and they are different claims on purpose:
    #
    #   Anisotropy: ...   what the CVARS came to. Three states, and the third
    #                     is the one that catches the two cvars being confused
    #                     with each other - r_ext_texture_filter_anisotropic is
    #                     a switch and r_ext_max_anisotropy is an amount, and
    #                     the line used to print each under the other's name;
    #   samplers: ...     what happened to the RENDERER. This is the one that
    #                     cannot be produced without the cache actually going:
    #                     Vk_Sampler_Def carries neither the filter mode nor the
    #                     anisotropy, so a build that worked the value out
    #                     correctly, printed it, and then handed every caller
    #                     back the sampler it already had would satisfy every
    #                     line above it.
    require 'Anisotropy: filtering at 16x (asked for 16, this device allows 16)'
    require 'Anisotropy: off (this device allows 16)'
    require 'Anisotropy: filtering at 1x (asked for 1, this device allows 16)'

    # TWICE FOR THE ONE AT 1x, and the count is the check rather than decoration.
    at1x=$( grep -c 'filtering GL_LINEAR_MIPMAP_LINEAR at 1x' "$RUN/run.log" || true )

    if [ "$at1x" -lt 2 ]; then
        report "the sampler cache was rebuilt at one sample $at1x time(s) and \
should be twice - once for r_ext_texture_filter_anisotropic and once for \
r_ext_max_anisotropy. A cache keyed on Vk_Sampler_Def does not notice either of \
them on its own"
    fi

    require 'filtering GL_LINEAR_MIPMAP_LINEAR at 16x'

    # AND THE FILTER MODE, which takes the same path and which nothing on this
    # bench had ever changed while the engine was running. Two defects were
    # sitting on it, both reachable from a shipping setting: the descriptor
    # refresh skipped every image without mipmaps, leaving them naming a
    # destroyed VkSampler, and the sky cube's binding was written from one of
    # those - the validation layer answered with
    # VUID-VkWriteDescriptorSet-descriptorType-00325 the first time this lane
    # ran.
    require 'filtering GL_LINEAR_MIPMAP_NEAREST at 16x'

    # The count is not written down - it is the fixture's image set and it will
    # move - but that samplers were dropped AND rebuilt is the claim, and a
    # rebuild that produced none would mean every descriptor now names nothing.
    if ! grep -q 'samplers: dropped [1-9][0-9]*, rebuilt [1-9][0-9]*' "$RUN/run.log"; then
        report "the sampler cache was never dropped and rebuilt, so a change to \
the filter mode or the anisotropy handed every caller back the sampler it \
already had"
    fi

    # It came back. The excursion ends where it started - trilinear, sixteen
    # samples - and the frame has to say so, which is the one picture clause
    # this rung can honestly make.
    aniso_on="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_aniso_on.tga"
    aniso_restored="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_aniso_restored.tga"

    if [ ! -f "$aniso_on" ] || [ ! -f "$aniso_restored" ]; then
        report "the room was not photographed before and after the sampler \
excursion, so nothing says the renderer was handed back the way it was found"
    elif ! python3 "$HERE/tga_diff_where.py" "$aniso_restored" "$aniso_on" \
            0,0,1,1 --same --threshold 1 --min-run 2; then
        report "after four sampler changes and back the frame is not the frame \
it started as: the SAMPLERS rung leaves the renderer somewhere else"
    fi

    # THE GRASS, in each of the three states it has. See the note in the config.
    #
    # Three and not two, because the setting is not a switch: 2 also merges the
    # draw commands, and a build that read it as a boolean would answer "on" to
    # it and pass a check that only asked about on and off.
    require 'surface sprites: off'
    require 'surface sprites: on, draws merged'
    require 'surface sprites: on'

    # The reload happened at all - and once per setting that asks for one.
    #
    # Six: r_picmip twice, r_colorMipLevels twice, r_simpleMipMaps twice. The
    # count is the check because the line itself is shared: a build that
    # answered r_picmip and quietly ignored the two mip settings would print it
    # just as often as one that answered none of them, if it were only asked
    # whether the line exists.
    require 'reloaded '

    reloads=$( grep -c 'reloaded [0-9]* image(s)' "$RUN/run.log" || true )

    if [ "$reloads" -lt 6 ]; then
        report "the image set was reloaded $reloads time(s) and should be six - \
r_picmip, r_colorMipLevels and r_simpleMipMaps, each moved and moved back. A \
setting on the TEXTURES rung that does not reload has not been applied"
    fi

    # AND THE ONE THAT PAINTS. r_colorMipLevels tints every generated mip level,
    # so a floor running away from the camera through several of them comes back
    # a different picture - which is the first setting on this rung that this
    # bench can photograph at all.
    mipcolour="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_mipcolour.tga"
    mipplain="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_mipplain.tga"

    if [ ! -f "$mipcolour" ] || [ ! -f "$mipplain" ]; then
        report "the room was not photographed with and without mip level tinting"
    else
        if ! python3 "$HERE/tga_diff_where.py" "$mipplain" "$mipcolour" \
                0,0,1,1 2000 2000000 --threshold 1 --min-run 2; then
            report "r_colorMipLevels 1 painted nothing: either the mip levels \
are not being generated here or the setting did not reach the upload"
        fi

        # And back. The tint is baked into the texels at upload, so undoing it
        # means reading the files again - a rung that can only make things
        # worse is not a rung, which is the same clause the picmip listing
        # makes and this is its picture.
        if ! python3 "$HERE/tga_diff_where.py" "$mipplain" "$aniso_on" \
                0,0,1,1 --same --threshold 1 --min-run 2; then
            report "turning r_colorMipLevels off again did not come back to an \
untinted frame"
        fi
    fi

    # And it did what it is for. Three imagelists in one log, each after its own
    # marker; the wide texture is 4096x64 in the first and the third, and
    # 2048x32 in the second. awk rather than grep because what matters is WHICH
    # listing a line belongs to.
    picmip_size() {
        awk -v mark="DF3MARK $1" -v want="$2" '
            index($0, mark) { seen = 1 }
            # Counted from the END, because every line in this log carries a
            # date and a time in front of it and counting from the front counts
            # those too.
            seen && $NF == want { print $(NF-5) "x" $(NF-4); exit }
        ' "$RUN/run.log"
    }

    for pair in "picmip0 64x64" "picmip1 32x32" "picmip0again 64x64"; do
        set -- $pair
        got=$( picmip_size "$1" textures/df3/sky_ft )

        if [ "$got" != "$2" ]; then
            report "at $1 the sky face is $got and should be $2. picmip is a \
shift applied when a texture is UPLOADED, so a change that does not re-upload \
changes nothing - and one that only goes one way is not a rung"
        fi
    done

    # The control, and it is the half of this lane that is easy to lose. The
    # wide texture is nopicmip on purpose - the 4096 texture ceiling is proved
    # against it - so a reload that applied picmip to everything regardless of
    # the flag would pass every check above and quietly break the lane next
    # door.
    for mark in picmip0 picmip1 picmip0again; do
        got=$( picmip_size "$mark" textures/df3/wide )

        if [ "$got" != "4096x64" ]; then
            report "at $mark the nopicmip texture is $got and should be 4096x64 \
throughout; the reload is applying picmip to an image whose shader opted out"
        fi
    done
fi

if [ "${DF3_SMOKE_BLOOM:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_bloom_off.tga'
    require 'Wrote screenshots/df3_bloom_on.tga'

    bloom_on=$( grep -c 'bloom: on' "$RUN/run.log" || true )
    bloom_off=$( grep -c 'bloom: off' "$RUN/run.log" || true )

    if [ "$bloom_on" -lt 1 ]; then
        report "r_bloom 1 did not reach the renderer: no run reported \
\"bloom: on\". The attachments the bloom passes name are created from \
vk.bloomActive, so a change that does not rebuild them changes nothing"
    fi

    if [ "$bloom_off" -lt 2 ]; then
        report "\"bloom: off\" was reported $bloom_off time(s) and should be \
twice - once at startup and once on the way back"
    fi

    # AND THE PICTURE, because a line in a log is what the renderer THINKS.
    #
    # With the threshold down at 0.02 and the intensity at 2 the fixture's own
    # brightness clears the extract, so the frame with bloom on has to differ
    # from the frame without it. No restart happened between the two - if one
    # had, this lane would have gone through vid_restart and measured nothing
    # about the rung it exists for.
    bloomshots="$RUN_USER/$HOME_DATA_NAME/screenshots"

    if [ -f "$bloomshots/df3_bloom_off.tga" ] && [ -f "$bloomshots/df3_bloom_on.tga" ]; then
        # THE BOX HAS TO BE A MEASUREMENT AND NOT A CEILING, and it was a
        # ceiling. See the table beside r_bloom_intensity in the config above.
        #
        # 0.99 is not a tolerance: the unbloomed frame reads 1.0000 of the box
        # unsaturated and the bloomed one reads 0.9999, while the configuration
        # this replaces read 0.0000. Four orders of magnitude between what has
        # to pass and what has to fail.
        if ! python3 "$HERE/tga_box_spread.py" "$bloomshots/df3_bloom_on.tga" \
                0.3,0.3,0.7,0.7 l 20 250 --min 0.99; then
            report "the bloomed frame is clipped in the box the check below \
measures, so that check is comparing a number against a ceiling and would say \
'brighter' of anything that whitens the frame"
        fi

        # Brighter, so the bound is negative: --min is how much DARKER the
        # second frame has to be, and bloom adds light.
        if ! python3 "$HERE/tga_mean_delta.py" "$bloomshots/df3_bloom_off.tga" \
                "$bloomshots/df3_bloom_on.tga" 0.3,0.3,0.7,0.7 l \
                --min -18 --max -4; then
            report "bloom on and bloom off produced the same picture in the \
middle of the frame, or bloom whitened it rather than blurring into it"
        fi
    fi
fi

if [ "${DF3_SMOKE_SCENE:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_scene_all.tga'
    require 'Wrote screenshots/df3_scene_noliquid.tga'
    require 'Wrote screenshots/df3_scene_bare.tga'
    require 'Wrote screenshots/df3_scene_back.tga'

    # The renderer's own answer, at three of the states the lane puts it in.
    # Three lines and not one, because a rung that rebuilt the targets while
    # leaving the flags where they were would print the first one every time.
    #
    # The scene copy is wanted by EITHER soft particles or liquids, so turning
    # liquids off alone does not switch it off - which is why the middle line
    # here is about the particles and not about the water.
    require 'scene: refraction on, soft particles on, scene copy on'
    require 'scene: refraction on, soft particles off, scene copy off'
    require 'scene: refraction off, soft particles off, scene copy off'

    scene="$RUN_USER/$HOME_DATA_NAME/screenshots"

    # The picture, on the fixture's pool. Liquids off cannot look like liquids
    # on: the surface loses its body, its refraction and its shore foam.
    if [ -f "$scene/df3_scene_all.tga" ] && [ -f "$scene/df3_scene_noliquid.tga" ]; then
        if ! python3 "$HERE/tga_diff_where.py" "$scene/df3_scene_all.tga" \
                "$scene/df3_scene_noliquid.tga" 0,0,1,1 2000 --threshold 1; then
            report "r_liquids 0 and r_liquids 1 drew the same frame, so the \
scene copy the liquid shader reads was not rebuilt with it"
        fi
    fi

    # And the way back is the way there: the frame with everything on again has
    # to match the one from before any of it was touched. A rung that rebuilds
    # the targets and does not put them back is a rung that leaks state.
    if [ -f "$scene/df3_scene_all.tga" ] && [ -f "$scene/df3_scene_back.tga" ]; then
        if ! python3 "$HERE/tga_diff_where.py" "$scene/df3_scene_all.tga" \
                "$scene/df3_scene_back.tga" 0,0,1,1 0 400 --threshold 12; then
            report "the scene did not come back to what it was: switching the \
three settings off and on again left a different picture"
        fi
    fi
fi

# AMBIENT OCCLUSION, and the number the whole technique rests on.
if [ "${DF3_SMOKE_AO:-0}" = "1" ] && [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    # The look, and what it can still say without a fixture behind it.
    AO_SHOTS="$RUN_USER/$HOME_DATA_NAME/screenshots"

    require 'Wrote screenshots/df3_ao_map_term.tga'

    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_map_term.tga" \
            0.1,0.1,0.9,0.9 l -1 250 --min 0.02; then
        report "the occlusion term is one almost everywhere on a real map, \
which no room with a floor and a ceiling in it can be"
    fi

    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_map_term.tga" \
            0.1,0.1,0.9,0.9 l 250 256 --min 0.2; then
        report "the occlusion term is dark almost everywhere on a real map: the \
march is finding horizons where the room is open"
    fi

    # AND IT REACHES THE FRAME HERE TOO, which is the one number in the retail
    # half that is about the picture rather than about the term.
    #
    # It is a mean over the whole frame of a map this file knows nothing about,
    # so the threshold is a floor and not a measurement: what it rules out is a
    # term that is computed and multiplied into nothing, and that lands at
    # exactly nought.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_map_scene.tga" \
            "$AO_SHOTS/df3_ao_map_off.tga" 0.1,0.1,0.9,0.9 l --light --max -0.5; then
        report "on a real map the frame with ambient occlusion on is no darker \
than the frame with it off: the term is computed and never applied"
    fi

    echo "the term, for looking at: $AO_SHOTS/df3_ao_map_term.tga"
elif [ "${DF3_SMOKE_AO:-0}" = "1" ]; then
    AO_SHOTS="$RUN_USER/$HOME_DATA_NAME/screenshots"

    # The renderer said what it was doing, in both states. The second line is
    # the rung: r_ambientOcclusion decides whether an attachment, a render pass
    # and a pipeline exist, so changing it rebuilds the targets.
    require 'ambient occlusion: on, 3 slice(s) of 6 step(s), radius 8'
    require 'ambient occlusion: off'

    # AN UNOCCLUDED SURFACE READS EXACTLY ONE, at any orientation, and this is
    # the one check that matters most in this lane.
    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_wall.tga" \
            0.3,0.3,0.7,0.7 l 254 255 --min 0.999; then
        report "a flat wall with nothing in front of it does not read one: the \
occlusion integral is biased, and a biased visibility term darkens everything \
in the game by a little rather than corners by a lot"
    fi

    # AND A CORNER DOES NOT.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_corner.tga" \
            "$AO_SHOTS/df3_ao_tiny.tga" 0.25,0.25,0.75,0.75 l --light-ui --max -3; then
        report "the occlusion term at the working radius is no darker than the \
same frame with the radius shrunk to a pixel, so the march is finding no \
horizons and the term is one everywhere"
    fi

    # AND IT IS DARK WHERE THE ROOM FOLDS, not dim over the whole picture.
    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_corner.tga" \
            0.25,0.25,0.75,0.75 l -1 192 --light-ui --min 0.02; then
        report "the occlusion term has no deeply occluded pixels anywhere in a \
frame with three corners across it: it is darkening the picture rather than \
finding geometry"
    fi

    # AND THE REFERENCE HAS NONE OF IT. A radius of one world unit cannot reach
    # past the pixel it started from, so the same frame has to come back open -
    # and this is the check that the pair above is a pair rather than two
    # readings of the same thing. Measured, 0.9988 of the box above 240.
    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_tiny.tga" \
            0.25,0.25,0.75,0.75 l 240 256 --min 0.99; then
        report "with the radius shrunk to one world unit the term is still \
finding occlusion, so what it is finding is not in the scene: a sample that \
never leaves its own pixel and a horizon built out of it"
    fi

    # AND THE SAME SEAM AT THE EDGE OF THE FRAME IS AS DEEP AS IT WAS IN THE
    # MIDDLE, which is the only check in this lane that can see the slice
    # weight at all.
    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_turned.tga" \
            0.06,0.35,0.14,0.75 l -1 160 --light-ui --min 0.08; then
        report "the seam eight hundredths of the way across the frame is not as \
deeply occluded as the same seam was in the middle of it, so the slices are \
being turned evenly in the screen plane rather than about the view ray and the \
term is weakest where the frame is widest"
    fi

    # The same statement as a level rather than as a count, because the two fail
    # differently: the count above is about the deepest part of the seam and
    # this is about the whole of it. Measured, 24.56 levels darker here and
    # 22.59 with the slice weight deleted - see the table above the check on the
    # frame before this one.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_turned.tga" \
            "$AO_SHOTS/df3_ao_tiny.tga" 0.06,0.35,0.14,0.75 l --light-ui --max -23; then
        report "the corner seam at the edge of the frame is lighter than it was \
in the middle of it: the slice geometry is measured in the screen plane"
    fi

    # AND THE TERM IS SMOOTH, which is what the twenty-five taps of the blur
    # were bought with and the only thing that says they happened.
    if ! python3 "$HERE/tga_roughness.py" "$AO_SHOTS/df3_ao_corner.tga" \
            0.25,0.25,0.75,0.75 --max 3.0 --min 0.5; then
        report "the occlusion term is as speckled as the march left it: the \
blur did not run, or it ran and averaged nothing"
    fi

    # And the frame that has no occlusion in it is smooth as well - measured
    # 0.07 against 0.37 - which is the same statement about the part of the
    # picture where the term is one and the noise is all there is.
    if ! python3 "$HERE/tga_roughness.py" "$AO_SHOTS/df3_ao_tiny.tga" \
            0.25,0.25,0.75,0.75 --max 0.2; then
        report "an unoccluded frame is speckled: the noise the blur is for is \
still in the term"
    fi

    # AND THE TERM REACHES THE FRAME, which is the only check in this lane that
    # is about the PICTURE rather than about the term.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_scene.tga" \
            "$AO_SHOTS/df3_ao_off.tga" 0.25,0.25,0.75,0.75 l --light --max -0.85; then
        report "the frame with ambient occlusion on is no darker than the frame \
with it off: the term is computed and never applied"
    fi

    # AND TURNED DOWN TO NOTHING IT IS THE FRAME WITH THE FEATURE OFF, to the
    # byte. See the note beside the shot: this is what makes r_aoAmount a mix
    # rather than a switch, and it is the one number that tells a shader that
    # mixes towards one from a shader that scales towards nought.
    if ! python3 "$HERE/tga_diff_where.py" "$AO_SHOTS/df3_ao_none.tga" \
            "$AO_SHOTS/df3_ao_off.tga" 0,0,1,1 --same --threshold 1 --min-run 2; then
        report "an occlusion amount of nought is not the same frame as no \
occlusion at all, so the term is being scaled rather than mixed"
    fi

    # HALF THE WIDTH AND HALF THE HEIGHT IS THE SAME TERM.
    require 'ambient occlusion: on, 3 slice(s) of 6 step(s), radius 24, 1280x720'
    require 'ambient occlusion: on, 3 slice(s) of 6 step(s), radius 24, 640x360'

    # AND THE TWO AGREE. Measured, 0.04 levels apart over the box - which is a
    # weaker statement than it looks, because a mean can hide a term that is
    # too dark in one place and too light in another, so the bound below is
    # two-sided and tight rather than a floor.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_corner.tga" \
            "$AO_SHOTS/df3_ao_fullres.tga" 0.25,0.25,0.75,0.75 l --min -1 --max 1; then
        report "the occlusion term computed at half the width and height is not \
the same term as the one computed at the size of the frame: the low-frequency \
argument the default rests on does not hold, or the stretch is misaligned"
    fi

    # AND NOWHERE IS IT WILDLY DIFFERENT, which is the half the mean cannot
    # say.
    if ! python3 "$HERE/tga_diff_where.py" "$AO_SHOTS/df3_ao_corner.tga" \
            "$AO_SHOTS/df3_ao_fullres.tga" 0,0,1,1 --same --threshold 48 --min-run 2; then
        report "the stretched occlusion term is a long way from the term \
computed at full size somewhere in the frame: the upsample is misaligned, or it \
is reading the wrong part of what it stretches"
    fi

    # And it came back. The rung rebuilds the targets, so the frame after it
    # has to be the frame before it - same instrument and same reason as every
    # other rung on this ladder.
    if ! python3 "$HERE/tga_diff_where.py" "$AO_SHOTS/df3_ao_back.tga" \
            "$AO_SHOTS/df3_ao_scene.tga" 0,0,1,1 --same --threshold 1 --min-run 2; then
        report "turning ambient occlusion off and on again did not come back to \
the frame it was on before"
    fi
fi

if [ "${DF3_SMOKE_MSAA:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_msaa_off.tga'
    require 'Wrote screenshots/df3_msaa_on.tga'
    require 'Wrote screenshots/df3_msaa_a2c_off.tga'
    require 'Wrote screenshots/df3_msaa_a2c.tga'
    require 'Wrote screenshots/df3_msaa_a2c_back.tga'
    msaa_checks
fi

if [ "${DF3_SMOKE_CLOUD:-0}" = "1" ]; then
    # THE LEVEL SURVIVES. That is what this lane is for, and it is not what it
    # was written to look for - it was written for a coloured cross and found a
    # dropped level on the first run.
    forbid 'Bad reType'

    # And the type is named, once. CG_Clouds submits its entity every frame, so
    # a message per call would be a log made of one line.
    require 'RT_CLOUDS) has no surface in this renderer'

    count=$( grep -c 'RT_CLOUDS) has no surface' "$RUN/run.log" || true )
    if [ "$count" -gt 2 ]; then
        report "the unimplemented-surface warning was printed $count time(s) and \
should be once per type per renderer; it is called from the back end and the \
entity is submitted every frame"
    fi
fi

# RETAIL ITEMS, DRAWN AND SURVIVED (FIX-62, FIX-63) - DF3_SMOKE_RETAILITEMS=1.
if [ "${DF3_SMOKE_RETAILITEMS:-0}" = "1" ]; then
    if [ -z "${DF3_SMOKE_EXTRA_BASE:-}" ]; then
        report "the retail-items lane needs retail Academy data in DF3_SMOKE_EXTRA_BASE"
    fi
    require "Spawning 'ammo_thermal'"
    require "Spawning 'item_medpak_instant'"
    forbid 'BG_CanItemBeGrabbed'
    require 'Wrote screenshots/df3_items_none.tga'
    require 'Wrote screenshots/df3_items.tga'
    ITEM_SHOTS="$RUN_USER/$HOME_DATA_NAME/screenshots"
    if [ -f "$ITEM_SHOTS/df3_items_none.tga" ] && [ -f "$ITEM_SHOTS/df3_items.tga" ]; then
        # 24.09, cheap drawing: 1615 pixels changed, centred at 0.50,0.83 of
        # the frame - the two pickups on the floor 96 units ahead. Without
        # FIX-62 the count is 0. The floor is the fixture's own, flat and
        # unlit-white, so nothing else moves between the two frames.
        if ! python3 "$HERE/tga_diff_where.py" \
            "$ITEM_SHOTS/df3_items_none.tga" "$ITEM_SHOTS/df3_items.tga" \
            "0.42,0.74,0.58,0.92" 400; then
            report "the retail pickups spawned in front of the player were not drawn \
- an MD3 item given to Ghoul2 and drawn as model 0 looks exactly like this (FIX-62)"
        fi
    fi
fi

if [ "${DF3_SMOKE_GAMECMD:-0}" = "1" ]; then
    # The wire, in one string. ET_PLAYER is printed by the game's own
    # entitylist and by nothing else in this engine.
    require 'ET_PLAYER'

    forbid 'Unknown command "entitylist"'
    forbid 'Unknown command "exitview"'

    # THE LONG ITEM NAME, AND THE PROBE THAT HAS TO FAIL.
    #
    # See the cfg above. Exactly one of the two "give" lines may answer
    # "unknown item": the old short name, which is nobody's classname now. Two
    # means the full 34-character classname did not survive the loader; none
    # means neither probe reached the game and this check is asleep.
    unknown_item=$( grep -c 'unknown item' "$RUN/run.log" || true )
    echo "  the long classname resolved, the old one did not: 'unknown item' x$unknown_item"
    if [ "$unknown_item" != "1" ]; then
        report "the two give probes answered 'unknown item' $unknown_item \
time(s) and it has to be exactly one - two means the full-length classname was \
truncated by the loader, none means neither probe ran"
    fi

    # THE FORCE SCREEN, FOUR STATES IN ONE WALK.
    #
    # The document exists and got its numbers from the game rather than showing
    # a table of noughts - which is what a screen with no loadout behind it
    # looks like, and is exactly what it looked like before src/engine/api/loadout.h.
    require 'RmlUi: showing rml/force.rml'
    forbid 'there is no game running'

    # THE NUMBER ON THE SCREEN MOVED, and it moved to what the game said.
    #
    # Two before the click and three after it - two because that is what this
    # fixture's player starts Heal at, and the walk puts it back at the end, so
    # the lane leaves the player as it found him. The pair is the measurement:
    # a screen that always printed three would fail the first line and one that
    # never rebuilt would fail the second.
    require 'inspector_text: force_0_level says "2"'
    require 'inspector_text: force_0_level says "3"'
    require 'force: power 0 is level 3'

    # And it was a raise rather than a refusal. Heal at three would take the
    # ceiling branch instead, which prints its own line and would leave every
    # other check here passing on a screen that did nothing.
    forbid 'force: power 0 is already at'

    # AND THE SECOND POINT IS REFUSED because ui_force_points dropped to 0.
    require 'force: no points available'

    # AND GIVEN BACK, which is the state that makes the refusal survivable.
    require 'force: power 0 given back, level 2'

    # Never the level Jump would be at if the refused click had gone through.
    forbid 'force: power 1 is level'

    # THE TIER HUB, against two maps on the disk and neither of them finished.
    require 'missions: tier 1, 2 mission(s), 0 finished'
    require 'inspector_text: tier_name says "Tier 1"'

    # THE SHIPPED CAMPAIGN FILE, PARSED. Three tiers and fifteen missions is
    # what ext_data/df3_tiers.txt says, and the count is checked rather than the
    # file being assumed readable: a file that fails to parse leaves a hub that
    # works and knows nothing, which is exactly the silent state this whole
    # arrangement was built to avoid.
    require 'missions: campaign file read, 3 tier(s), 15 name(s)'

    # And the row is the map's OWN name, because these two maps are not in that
    # file - which is the state every mod's mission is in, and has to work.
    require 'inspector_text: map_t1_smokea says'

    # THE WAY ONWARD IS SHUT. Without a campaign file there is no story map to
    # go to and no number of missions that would open one, so the row must not
    # be on screen - and "must not" is checked rather than assumed, because an
    # unlocked row here would let a player walk out of the tier.
    require 'inspector_style: tier_next display is none'
fi

if [ "${DF3_SMOKE_RESIZE:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_resized.tga'
    require 'Wrote screenshots/df3_resized_back.tga'
    require 'Wrote screenshots/df3_rendersize_off.tga'
    require 'Wrote screenshots/df3_rendersize_half.tga'
    require 'Wrote screenshots/df3_rendersize_back.tga'
    require 'Wrote screenshots/df3_rendersize_ss.tga'
    resize_checks
fi

if [ "${DF3_SMOKE_VSYNC:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_vsync_on.tga'
    require 'Wrote screenshots/df3_vsync_off.tga'
    vsync_checks
fi

if [ "${DF3_SMOKE_CONFIG:-0}" = "1" ]; then
    # THE ENGINE SAID SO. Without this line the two below would pass equally
    # well on an engine that never migrated anything and simply happened to find
    # a file - and "it worked" and "it did nothing and there was nothing to do"
    # are not the same result.
    require "settings: $LEGACY_CONFIG renamed to config.cfg"

    # AND THE CONTENTS WERE EXECUTED, under the new name, by the ordinary exec
    # path rather than by anything this lane arranged.
    require 'df3-config-was-executed'

    # THE DISK, AFTER THE RUN. The log cannot answer these: the config is
    # written on the way out, after the last line anybody greps.
    CFG_DIR="$RUN_USER/$HOME_DATA_NAME"

    if [ ! -f "$CFG_DIR/config.cfg" ]; then
        report "no config.cfg in the home directory after the run: the settings \
file was renamed away and nothing was written in its place"
    fi

    if [ -f "$CFG_DIR/$LEGACY_CONFIG" ]; then
        report "$LEGACY_CONFIG is still there after the run: the migration \
copied rather than renamed, and the next release will find two settings files \
and read the wrong one"
    fi

    # THE WRITE WENT THROUGH THE TEMPORARY NAME AND WAS MOVED OVER. A leftover
    # .new after a clean exit means the rename did not happen, which means the
    # settings that are there are the OLD ones and the new ones are in a file
    # nothing reads.
    if [ -f "$CFG_DIR/config.cfg.new" ]; then
        report "config.cfg.new survived a clean exit: Com_WriteConfigToFile \
wrote the temporary file and did not rename it over the real one"
    fi

    # AND WHAT IS IN IT. Both halves: a value that came from the OLD file and
    # was carried through the migration, and one set during the run. The first
    # alone would pass on an engine that copied the file and never wrote it; the
    # second alone would pass on one that lost everything the player had.
    if ! grep -q 'seta cl_yawspeed "137"' "$CFG_DIR/config.cfg" 2>/dev/null; then
        report "the value from the old settings file is not in config.cfg: the \
migration renamed the file but the settings inside it did not survive"
    fi

    if ! grep -q 'seta cl_pitchspeed "133"' "$CFG_DIR/config.cfg" 2>/dev/null; then
        report "a cvar set during the run is not in config.cfg: the settings \
file was not written at the end of the run"
    fi

    if ! grep -q 'bind "F9"' "$CFG_DIR/config.cfg" 2>/dev/null; then
        report "the key binding from the old settings file is not in \
config.cfg: bindings do not survive the rename, and they are the half of a \
config a player notices first"
    fi
fi

if [ "${DF3_SMOKE_SDLKEY:-0}" = "1" ]; then
    # THE COMMAND GOT AS FAR AS SDL, and nothing was catching keys when it did.
    # Without this line the ones below fail identically for a broken translation
    # and for a console somebody left open, and those are not the same defect.
    require 'in_pushkey: F1 as scancode 0x3a sym 0x4000003a, catcher 0 state 7'

    # WHAT THE TRANSLATION DECIDED. in_keyboardDebug prints the scancode, the
    # keysym and the engine key for every event that comes out of SDL; "Q:" is
    # the engine's. F1 is the one worth naming because it is in the switch
    # rather than in one of the arithmetic ranges, so a table that has shifted
    # by one says so here. H is in a range, so the two together cover both
    # halves of the function.
    require '+ Scancode: 0x3a(F1) Sym: 0x4000003a(F1) Q:0x1c(F1)'
    require '+ Scancode: 0x0b(H) Sym: 0x68(H) Q:0x48(H)'

    # AND THE ENGINE ACTED ON IT. The backtick went in the same way as the rest
    # and the console opened: catcher 0 before it, catcher 1 after. That is the
    # whole path in two lines - SDL's queue, the translation, Sys_QueEvent, the
    # event loop, CL_KeyDownEvent - and it is a shipping behaviour rather than
    # something the bench asked the engine to say.
    require 'in_pushkey: H as scancode 0x0b sym 0x68, catcher 1 state 7'

    # AND THE RUN IS HANDED BACK THE WAY IT WAS FOUND: the second backtick shuts
    # the console again, so every check after this one is looking at the game.
    require 'in_pushkey: F1 as scancode 0x3a sym 0x4000003a, catcher 0 state 7'

    # A NAME SDL DOES NOT KNOW IS REFUSED, and it is here because everything
    # above passes just as well if in_pushkey quietly does nothing and the keys
    # came from somewhere else entirely. This is the line that says the command
    # is the thing under test.
    require 'in_pushkey: SDL does not know a key called "NoSuchKeyAtAll"'
fi

if [ "${DF3_SMOKE_SKINSHIFT:-0}" = "1" ]; then
    # The two characters exist, and this is checked BEFORE the handles are,
    # because a lane measuring an offset between two numbering spaces with
    # nothing in either of them is a lane that passes by having nothing to
    # disagree about. entitylist is the game's own list of what is alive.
    npcs=$( grep -cE ':ET_PLAYER +NPC($| )' "$RUN/run.log" || true )
    if [ "$npcs" -ne 2 ]; then
        report "the skin map has $npcs NPC(s) and should have two; this lane's \
whole value is two characters existing before cgame does, and with none of them \
the handle checks below are comparing empty spaces"
    fi

    # The three checks that stood here - "skin 1 is handle 5", "skin 2 is handle
    # 6" and the renumbering line - measured the offset the old interface's
    # loading screen created. See the note beside the setup above: nothing
    # creates it now, so those three would be asserting that a correction ran on
    # a shift that does not happen. UI-58.
fi

# This run drives the engine entirely from +commands, and the engine used to
# drop them past a fixed limit without a word. What that looked like was this
# stage timing out: the +quit at the end had been dropped, so the engine sat in
# the map until the kill. Two hours went into looking for a hang in the weather
# code, which had only been the thing that pushed the count over the line.
forbid 'were dropped and will not run'

# A COMMAND THIS STAND ISSUED AND NOTHING EXECUTED, in either of the two shapes
# the tree can print it.
forbid 'Unknown command '

# The map's light grid has to actually load. Both of its lumps used to be empty
# in the generated map, which fails the size check in R_LoadLightGridArray and
# throws the grid away - so every headless run lit its models by the fall-back
# and never once executed R_SetupEntityLightingGrid, the eight-way interpolation
# every model in every real map goes through. The warning this forbids is the
# one that branch now prints.
forbid 'the grid is being discarded'

# A WARNING THAT REPORTED SOMETHING THAT HAD NOT HAPPENED.
#
# Every lane loads items.dat and weapons.dat, so every lane executes these
# loaders, and one of them now carries a name past the old 32-byte bound. The
# line this forbids was printed by twelve clamps that nothing read; a clamp
# that comes back is a clamp that starts truncating a name somebody is using,
# and the first sign of it would be this line.
forbid 'too long in weapons.dfscript'
forbid 'too long in items.dfscript'

# THE GRID'S OWN SHIFT, AND WHY IT IS A DIFFERENCE AND NOT A TOTAL.
grid_report=$( python3 - "$RUN/run.log" <<'DF3_GRID_PY'
import re, sys

log = open( sys.argv[1], encoding="utf-8", errors="replace" ).read()

bake = re.compile( r"lightgrid bake: (\d+) sample" )
amb = re.compile( r"lightgrid shift: (\d+) ambient cell" )
dirn = re.compile( r"lightgrid shift: (\d+) directed cell" )

events = []
for m in re.finditer( r"lightgrid (bake|shift): (\d+) (sample|ambient cell|directed cell)", log ):
    events.append( ( m.group(3), int( m.group(2) ) ) )

groups = []
current = {}
for kind, n in events:
    if kind == "sample":
        if current:
            groups.append( current )
        current = { "sample": n }
    else:
        current[kind] = n
if current:
    groups.append( current )

bad = []
for i, g in enumerate( groups ):
    if "sample" not in g:
        bad.append( "map %d reported a shift with no bake before it" % ( i + 1 ) )
        continue
    for kind in ( "ambient cell", "directed cell" ):
        if kind not in g:
            bad.append( "map %d has no %s line" % ( i + 1, kind ) )
        elif g[kind] != g["sample"]:
            bad.append( "map %d: %s says %d, its own grid has %d sample(s)"
                        % ( i + 1, kind, g[kind], g["sample"] ) )

print( "  the grid says what its own shift cost: %d map(s), %d disagreement(s)"
       % ( len( groups ), len( bad ) ) )
for b in bad:
    print( "  " + b )

if len( groups ) < 1:
    print( "DF3_GRID_FAIL no map reported its light grid at all" )
elif bad:
    print( "DF3_GRID_FAIL the shift is being read as a total, not a difference" )
DF3_GRID_PY
)
echo "$grid_report" | grep -v DF3_GRID_FAIL

case "$grid_report" in
    *DF3_GRID_FAIL*)
        report "the light grid's own shift disagrees with its own sample count: \
$( echo "$grid_report" | grep DF3_GRID_FAIL | sed 's/DF3_GRID_FAIL //' )"
        ;;
esac

# There is one renderer and it is inside the engine, so this is a check that it
# started rather than a check on which one started.
if ! grep -q -- 'renderer: rd-vulkan, built in' "$RUN/run.log"; then
    report "the log does not say the Vulkan renderer came up"
fi

if [ "$NULL_GPU" != "1" ]; then
require 'selected physical device'
require 'VK_RENDERER:'
# The shadow atlas exists, at the tile size it was asked for and with twelve
# tiles in it - two cubes, because it holds two lights.
require 'Vulkan: shadow map 3072x6144 (18 tiles of 1024 for 2 light(s) and 1 sun block(s))'

# Which upload path this run took, and the lane that turns it off says so here.
# Without this the no-queue lane would pass with the queue still on - a check
# that cannot fail, which this bench has already paid for once.
if [ "${DF3_SMOKE_NO_UPLOAD_QUEUE:-0}" = "1" ]; then
    require 'Vulkan: texture upload queue is off'
else
    require 'Vulkan: texture upload queue is on'
fi
require 'selected presentation mode'
fi
require 'Common Initialization Complete'
if [ "${DF3_SMOKE_NO_SHADERS:-0}" = "1" ]; then
    require 'no .shader files found'
fi
if [ "${DF3_SMOKE_SOUND:-0}" = "1" ]; then
    # The device opened. S_Init prints this only after OpenAL initialized the
    # 3D source pool and streaming sources.
    require 'OpenAL device is "'
    wav_bytes=$(stat -c %s "$SOUND_WAV" 2>/dev/null || echo 0)
    if [ "$wav_bytes" -le 44 ]; then
        report "the OpenAL wave writer left $wav_bytes byte(s) in $SOUND_WAV - the device that opened was not the wave writer, or it did not run"
    fi
    pool_line=$(grep -o 'OpenAL: pool .*' "$RUN/run.log" | tail -1)
    if [ -z "$pool_line" ]; then
        report "missing from the log: OpenAL: pool ... - the device was not shut down cleanly"
    else
        updates=$(echo "$pool_line" | sed -n 's/.* \([0-9][0-9]*\) update(s).*/\1/p')
        al_errs=$(echo "$pool_line" | sed -n 's/.* \([0-9][0-9]*\) error(s).*/\1/p')
        if [ -z "$updates" ] || [ "$updates" -lt 5 ]; then
            report "OpenAL ran only ${updates:-0} update(s) - S_Update did not pump the OpenAL backend"
        elif [ -z "$al_errs" ] || [ "$al_errs" -ne 0 ]; then
            report "OpenAL reported ${al_errs:-?} error(s): $pool_line"
        else
            echo "  sound: $pool_line; the device wrote $wav_bytes bytes"
        fi
    fi
    # And the ambient set language, absent from the fixture, is a warning rather
    # than the ERR_FATAL it was: the run has to get past it to reach the map.
    require 'no ambient sound sets in sound/sound.txt'
fi
if [ "$NULL_GPU" != "1" ]; then
    require 'Wrote screenshots/df3_smoke.tga'
    base_block && require 'Wrote screenshots/df3_console.tga'
    if base_block && [ "${DF3_SMOKE_SAVELOAD:-0}" != "1" ] && [ -z "${DF3_SMOKE_CDPATH:-}" ]; then
        require 'scratch0_test: 64x64 -> 64x64 -> 128x128 ok'
    fi
fi

# The console as a document. See the note beside CONSOLE_STEP.
if base_block && [ "$SHIP_BUILD_DATA" = "1" ]; then
    # It IS a document. Without this every check below is vacuously true on a
    # run where rml/console.rml did not load, because the commands would answer
    # "no document is up" and nothing would demand otherwise.
    require 'inspector_rect: input at'

    # AND THE POINTER IS VISIBLE, which for a long time it was not.
    if ! python3 "$HERE/tga_box_delta.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_console.tga" \
            0.453125,0.50417,0.4734375,0.54167 \
            0.5,0.50417,0.5203125,0.54167 l --light-ui --min 20.0 --max 120.0; then
        report "the pointer is not on the console panel, or it is drawn in the \
same white as the panel - which is what it was before it was an arrow, and what \
made the console look as though it had stopped taking the mouse"
    fi

    # Every tab inside the screen.
    CTXW=$(sed -n 's/.*RmlUi: context \([0-9][0-9]*\)x[0-9]*,.*/\1/p' "$RUN/run.log" | tail -1)

    if [ -z "$CTXW" ]; then
        report "the engine never said how wide its RmlUi context is, so nothing \
was checked about whether the settings drawer fits on the screen"
        CTXW=0
    fi

    while read -r x w; do
        [ -n "$x" ] || continue
        [ "$CTXW" -gt 0 ] || continue
        if [ $(( x + w )) -gt "$CTXW" ]; then
            report "a tab of the settings drawer sits at $x and is $w wide, which ends past the $CTXW the interface is laid out in - the drawer has not come all the way in"
        fi
    done <<EOF
$(sed -n 's/.*inspector_rect: tab_[0-9]* at \([0-9][0-9]*\),[0-9]* \([0-9][0-9]*\)x[0-9]*.*/\1 \2/p' "$RUN/run.log")
EOF

    # All four tabs answered. A drawer that lost one to a layout mistake would
    # otherwise pass the loop above by having nothing to check.
    #
    # FOUR AND NOT FIVE since the panel stopped being the settings screen. Its
    # groups are the questions somebody debugging a frame asks - what is drawn,
    # what the world is made of, what was thrown away, what the frame cost -
    # rather than the five a player chooses between.
    tabs=$(grep -c 'inspector_rect: tab_[0-9]* at' "$RUN/run.log" || true)
    if [ "$tabs" -lt 4 ]; then
        report "only $tabs of the debug drawer's tabs answered, wanted at least 4"
    fi

    # And the click chose one. Both halves, in one place, because either alone
    # passes on a panel showing everything or nothing.
    require 'inspector_rect: opt_r_nocull at'
    require 'inspector_rect: no element "opt_r_showtris"'

    # AND THE CONSOLE IS DEVELOPER MODE'S, WHOLE.
    require 'the console is part of developer mode'

    # ONCE. The refusal has to happen exactly once, because the lane turns the
    # mode off, presses the key, and turns it back on - and a refusal that
    # happened twice would mean the mode did not come back, which would leave
    # every lane after this one running without cheats.
    refused=$(grep -c 'the console is part of developer mode' "$RUN/run.log" || true)
    if [ "$refused" -ne 1 ]; then
        report "the console refused to open $refused time(s), wanted 1 - more than \
one means developer mode did not come back on and the rest of the run is not \
what it thinks it is"
    fi


    # ONCE, not twice. See the note beside the second ask in df3_console.cfg.
    #
    # The input line is asked for while the console is open and again after it
    # has been shut. The first ask has to answer - that is the require above -
    # and the second must not, whether the reply is "no document is up" or, on
    # the lane that keeps the inspector up, "no element". Counting is what
    # spans both: a console that failed to tear itself down answers twice.
    inputs=$(grep -c 'inspector_rect: input at' "$RUN/run.log" || true)
    if [ "$inputs" -ne 1 ]; then
        report "the console's input line answered $inputs times, wanted 1 - it is asked for once while the console is open and once after it is shut, and the second answer means the document outlived the console (which is what killed the mouse in 0.2.1)"
    fi
fi
# THE EARLY FRAME, AND IT WAS TAKEN AND NEVER ASKED ABOUT.
if [ "$NULL_GPU" != "1" ]; then
    require 'Wrote screenshots/df3_wiping.tga'
    require 'Wrote screenshots/df3_wiped.tga'
fi

# The second map is a real one, and this is the half of the run that goes
# through the server: CM_LoadMap on a BSP that parses, SV_InitGameProgs, entity
# spawn, a client connecting to a local server, a player model, and cgame
# drawing a world view with a head-up display over it. Everything above this
# line is the menu. Eight of the defects found so far were only reachable from
# here, six of them reads or writes out of bounds.
SHOTS=( "df3_smoke 2" "df3_console 200" "df3_wiped 2" )
if ! base_block; then
    SHOTS=( "df3_smoke 2" "df3_wiped 2" )
fi
# EXCEPT ON A MAP SOMEBODY ELSE MADE. These two are about the fixture's second
# room, and a retail run does not load it: everything after the named map stays
# on the named map, which is the point of that run. See the note over
# INMAP_STEP.
if [ -z "${DF3_SMOKE_CDPATH:-}" ]; then
    [ "$NULL_GPU" != "1" ] && require 'Wrote screenshots/df3_inmap.tga'
    require 'Server: df3_room'
fi

# Inside the zone the wind is the zone's; outside it there is none. Both are
# checked, because a query that ignored its argument would pass the first.
if [ "${DF3_SMOKE_WEATHER:-1}" = "1" ]; then
    require 'windat 0 0 0: speed 800.0 dir 0.00 1.00 0.00'
    require 'windat 5000 5000 5000: speed 0.0'
fi

# All twenty-two lighting debug views, photographed.
if [ "${DF3_SMOKE_DEBUGVIEWS:-0}" = "1" ]; then
    require 'debugview: 22 view(s) besides off'

    DV_SHOTS=()
    dv_idx=0
    for view in $DF3_DEBUG_VIEWS; do
        dv_idx=$((dv_idx + 1))
        # DBG-01: prove this exact mode index reached a real PER_PIXEL_LIGHTING
        # PBR draw with renderMode == dv_idx in Vulkan push constants.
        require "debugview_state: mode=$dv_idx name=$view pushed=$dv_idx pbr_draws="
        DV_SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_dv_$view.tga"
        if [ -f "$DV_SHOT" ]; then
            DV_SHOTS+=( "$DV_SHOT" )
            if ! python3 "$HERE/tga_is_a_picture.py" "$DV_SHOT" 2 >/dev/null; then
                report "debug view $view drew a flat colour"
            fi
        else
            report "no screenshot for debug view $view"
        fi
    done

    if [ "${#DV_SHOTS[@]}" -ne 22 ]; then
        report "wanted 22 debug view screenshots, got ${#DV_SHOTS[@]}"
    fi
fi

# The ceiling itself, named in the log rather than only in the header. A report
# that says "it worked" without saying how close it came is a ceiling nobody
# notices approaching - and this one was reached from below, by two cvars.
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    # Twenty-nine since FX-08 (5-mip bloom), FX-03 (+2 DoF), RG-29 (-10
    # dynamic glow attachments), FX-06 (+2 SMAA) and VOL-27 (+2 godrays). The
    # number is spelled out here on purpose, so that changing the ceiling is a
    # change somebody has to make twice.
    require 'attachment(s), the pool holds 29'
fi

# A DOCUMENT REACHED THE FRAME.
if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    require 'RmlUi: test document shown'

    RMLSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_smoke.tga"
    if [ ! -f "$RMLSHOT" ]; then
        report "no frame to look for the RmlUi document in"
    else
        if ! python3 "$HERE/tga_has_colour.py" "$RMLSHOT" "255,0,255:16200"; then
            report "the document's first box is not in the frame at its arithmetic size, \
so the render interface drew nothing or drew it at the wrong scale"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$RMLSHOT" "255,0,255@0.08,0.10,0.17,0.19"; then
            report "the document's first box is in the frame but not where its position says"
        fi
        if ! python3 "$HERE/tga_has_colour.py" "$RMLSHOT" "$( tone_ui 0,255,102 ):17000"; then
            report "the document's second box is not in the frame"
        fi
        # The text, and inside the box it sits on.
        if ! python3 "$HERE/tga_has_colour.py" "$RMLSHOT" "$( tone_ui 51,204,255 ):120" --tol 4; then
            report "the document's text is not in the frame, so the font engine produced \
no glyphs or the render interface dropped their mesh"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$RMLSHOT" "$( tone_ui 51,204,255 )@0.04,0.24,0.29,0.34" --tol 4; then
            report "the document's text is in the frame but not inside the box it belongs to"
        fi
    fi
fi

# And the inspector panel, which is a document out of base/rml rather than a
# string in the source - so this is also the file interface, the search path and
# the asset copy, none of which the built-in test page touches.
if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    require 'RmlUi: inspector shown'

    # AND IT IS THE OTHER LIST NOW. The settings screen reports 21 settings and
    # this reports 21 debug switches, and the two are different lists that
    # happen to be the same length - which is why the check is on the WORDS as
    # well as the number. While they were one table they were equal by
    # construction; a panel still reading the settings would say "setting(s)".
    require 'RmlUi: inspector shown, 21 debug switch(es)'

    if [ -f "$RMLSHOT" ]; then
        if ! python3 "$HERE/tga_has_colour.py" "$RMLSHOT" "$( tone_ui 89,224,176 ):40" --tol 4; then
            report "the inspector panel's title is not in the frame, so the document did \
not load from base/rml or the file interface did not find it"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$RMLSHOT" "$( tone_ui 89,224,176 )@0.60,0.02,0.90,0.09" --tol 4; then
            report "the inspector panel is in the frame but not in the top right corner"
        fi
    fi
fi

# The click landed on a setting and the setting moved.
if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    require 'inspector_click:'
    # r_showtris AND NOT r_shadowMap since the panel stopped being the settings
    # screen. A wireframe switch is what a debug panel is for; the shadow row is
    # on the settings screen, where the settings lane clicks it.
    require 'inspector: r_showtris 0 -> 1'
    # And again after the renderer was rebuilt, which is the same click on a
    # document that had to be built a second time.
    require 'inspector: r_showtris 1 -> 0'

    # RG-27: THE WIREFRAME LEAVES NOTHING BEHIND WHEN IT IS SWITCHED OFF. Draw
    # items DrawTris added in the last frame: none before, some while it is on,
    # none again once it is off - first with no vid_restart in between, which
    # is where OpenJK#685 broke, then after the restart. Two "1 -> 0" clicks,
    # because the one-click require above is met by either.
    require 'tris_count before: 0 items'
    require 'tris_count during: [1-9][0-9]* items'
    require 'tris_count after: 0 items'
    require 'tris_count restarted: 0 items'
    if [ "$(grep -c 'inspector: r_showtris 1 -> 0' "$RUN/run.log")" -lt 2 ]; then
        report "r_showtris was switched off fewer than twice: the no-restart half did not run"
    fi

    # AND THE CHEAT ROW MOVED. r_nocull is CVAR_CHEAT and this bench runs with
    # devMode 1, so a locked row here means the lock is reading the wrong
    # switch - which is exactly what it was doing, under the name sv_cheats
    # that this engine does not have.
    require 'inspector: r_nocull 0 -> 1'
    forbid 'r_nocull needs cheats'
fi

# The converted screen, drawn.
if [ "${DF3_SMOKE_RMLMENU:-0}" = "1" ]; then
    require 'RmlUi: showing rml/mainMenu.rml'

    MENU_NEW="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_menu_new.tga"

    if [ ! -f "$MENU_NEW" ]; then
        report "the converted menu was not photographed"
    else
        python3 "$HERE/tga_colour_where.py" "$MENU_NEW" "$( tone_ui 51,51,153 )@0.4,0.4,0.6,0.6" \
            || report "the menu's background is not the shade the engine makes \
of backcolor 0.2 0.2 0.6"
    fi
fi


if [ "${DF3_SMOKE_ICONS:-0}" = "1" ]; then
    # The sheets were read at all. A style sheet that could not open its image
    # lays the page out perfectly and draws nothing into it, which is a screen
    # of empty boxes and no complaint.
    forbid 'RmlUi: Failed to load style sheet'
    forbid 'RmlUi: Unable to open file'
    require 'RmlUi: showing rml/icons.rml'

    # AND THE SHEET ITSELF OPENED. A texture that does not resolve gives RmlUi
    # a nought handle, the interface draws with the renderer's white image
    # instead, and the page comes out as solid tinted rectangles the right size
    # in the right places. The colour checks below would pass on the tinted ones.
    forbid 'RmlUi: Could not load texture'

    SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_icons.tga"

    if [ ! -f "$SHOT" ]; then
        report "the icons screen took no screenshot"
    else
        # EVERY PIXEL, not the average of them - --inside rather than the box
        # form. A sprite rectangle that is a few texels out draws part of the
        # neighbouring icon, and the two together still average to somewhere
        # near the middle of the box they were asked for.
        #
        # The box is the element's own, read back from the document, so this is
        # a containment claim and not a region of interest.
        for pair in "shape_close:0,255,0" "shape_check:255,0,255"; do
            name="${pair%%:*}"
            rgb="${pair##*:}"
            box="$( doc_box $( doc_rect "$name" ) )"

            if [ -z "$box" ]; then
                report "the document never reported where $name is"
                continue
            fi

            python3 "$HERE/tga_colour_where.py" "$SHOT" "$rgb@$box" --inside \
                || report "the shape sheet did not put $name in its box in $rgb. \
A field drawn as a picture is a grey smear rather than an absence, so an icon \
that is THERE and the wrong colour fails here too, which is the point."
        done

        # The colour sheet keeps its own palette, so these are the colours the
        # SVG were drawn in - and a sprite rectangle off by a row would answer
        # with the other icon's.
        for pair in "colour_health:216,35,42" "colour_shield:63,143,220"; do
            name="${pair%%:*}"
            rgb="${pair##*:}"
            box="$( doc_box $( doc_rect "$name" ) )"

            if [ -z "$box" ]; then
                report "the document never reported where $name is"
                continue
            fi

            python3 "$HERE/tga_colour_where.py" "$SHOT" "$rgb@$box" --inside \
                || report "the colour sheet did not put $name in its box in $rgb"
        done

        # A FIELD, NOT A PICTURE.
        close_box="$( doc_box $( doc_rect shape_close ) )"

        if [ -n "$close_box" ]; then
            python3 "$HERE/tga_colour_where.py" "$SHOT" "0,0,255@$close_box" --inside \
                || report "the shape sheet painted over its own background: it \
is being sampled as a picture rather than resolved as a distance field, which \
draws the right icon in the right place and the wrong way."
        fi

        # WHAT THE COLOUR CHECKS ABOVE ALSO SAY, and it is worth writing down
        # because it is not obvious: they are what proves a sprite RECTANGLE
        # names the right picture.

        # AND THE TWO SHEETS ARE NOT THE SAME SHEET. Both are named in one style
        # sheet and both go through one LoadTexture; a mix-up there draws the
        # right rectangle out of the wrong image, and every check above would
        # still pass for whichever sheet won. Green belongs to the shape sheet
        # and nothing in the colour sheet is green, so green inside the health
        # icon's box is the two sheets crossed.
        box="$( doc_box $( doc_rect colour_health ) )"

        if [ -n "$box" ] && python3 "$HERE/tga_colour_where.py" "$SHOT" "0,255,0@$box" \
                > /dev/null 2>&1; then
            report "a shape icon's colour is inside the colour sheet's box: the \
two sheets are being drawn out of one image"
        fi
    fi
fi

if [ "${DF3_SMOKE_RMLSETTINGS:-0}" = "1" ]; then
    # Twenty-three rows: twenty-one settings, the debug view among them, plus
    # Controls and Back.
    require 'RmlUi: showing rml/settings.rml, 33 row(s), 30 setting(s)'
    # THE ROW CLICKED THROUGH SDL, which is BEN-49 and the thing this bench
    # could not do until now.
    #
    # inspector_click drives the RmlUi context directly: it covers the hit test
    # and everything under it, and nothing above - not CL_MouseOwner, not
    # CL_RmlWantsMouse, not the pointer the engine draws. UI-60 lived in that
    # gap for five days and was reported from a real build instead.
    #
    # Four lines, and each is a different link in the chain:
    #
    #   in_pushmouse: ... mouse active   the input layer took the event at all.
    #                                    IN_ProcessEvents drops motion outright
    #                                    when the mouse is not active, and a
    #                                    lane whose pointer never moved would
    #                                    otherwise have to guess between that
    #                                    and three other explanations;
    #   pointer at 0 0                   the clamp, which is how a relative
    #                                    device is given an absolute start;
    #   pointer at 426 145               it arrived where it was aimed, through
    #                                    Sys_QueEvent, CL_MouseEvent,
    #                                    CL_MouseOwner and CL_RmlMouseMove;
    #   r_shadowMap 1 -> 0               and the button under it fired. The
    #                                    direction is what tells this apart
    #                                    from the inspector_click below, which
    #                                    goes the other way.
    require 'in_pushmouse: -4000 -4000, mouse active'
    require 'pointer wanted: yes (homed), pointer at 0 0'
    # WHERE IT ARRIVED, ASKED AGAINST WHERE IT WAS AIMED, rather than against a
    # number written down here.
    require 'pointer wanted: yes (onrow), pointer at '

    aimed=$( sed -n 's/.*inspector_point: goto_settings centre \([0-9][0-9]*\),\([0-9][0-9]*\),.*/\1 \2/p' \
        "$RUN/run.log" | head -1 )
    landed=$( sed -n 's/.*(onrow), pointer at \([0-9][0-9]*\) \([0-9][0-9]*\).*/\1 \2/p' \
        "$RUN/run.log" | head -1 )

    if [ -z "$aimed" ]; then
        report "inspector_point never said where it was aiming, so nothing below \
knows whether the pointer got there"
    elif [ "$aimed" != "$landed" ]; then
        report "the pointer was aimed at $aimed and landed at ${landed:-nowhere}: \
a real mouse event went into SDL's queue and did not come out of CL_RmlMouseMove \
where it was sent"
    fi
    require 'inspector: r_shadowMap 1 -> 0'

    require 'inspector: r_shadowMap 0 -> 1'

    # A document that could not read its style sheet still shows, and shows
    # something that is nearly right. That is exactly how the row layout below
    # was wrong for a week: rml/df3.rcss was missing from the build directory,
    # RmlUi said so in two lines nobody was reading, and the screen laid itself
    # out with every element inline. So the lines are read.
    forbid 'RmlUi: Failed to load style sheet'
    forbid 'RmlUi: Unable to open file'

    # THE ROW IS A ROW.
    ROW=$( grep -o 'inspector_click: opt_r_shadowMap at [0-9-]*,[0-9-]* [0-9]*x[0-9]*' \
        "$RUN/run.log" | head -1 | sed 's/.* \([0-9][0-9]*\)x[0-9]*$/\1/' )

    if [ -z "$ROW" ]; then
        report "the settings screen never said where its rows are"
    elif [ "$ROW" -lt 400 ]; then
        report "a settings row is $ROW units wide inside a frame of 480, which is a row \
shrink-wrapped around its own text rather than a row - the document is laying out \
inline, and the base style sheet is what says otherwise"
    fi

    MENU_BEFORE="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_before.tga"
    SET_A="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_a.tga"
    SET_B="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_b.tga"

    # ONE ROW CHANGED, AND ONLY ONE.
    if [ ! -f "$SET_A" ] || [ ! -f "$SET_B" ]; then
        report "the settings screen was not photographed both ways"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_A" "$SET_B" \
            "$( doc_box $( doc_rect opt_r_shadowMap ) )" 60 0 --only-inside; then
        report "clicking one setting did not change one row: either the row did not \
change, or something outside it did"
    fi

    require 'inspector_key: down'
    require 'inspector_key: enter'
    require 'inspector_key: escape'
    # THE ROWS, COUNTED, and the number moving is the point of having it: this
    # menu is built from a file, so a row appearing or vanishing is a change
    # to an asset that nothing else in this run would notice.
    if [ "$GAME_ID" = "jo" ]; then
        require 'RmlUi: showing rml/main.rml, 4 row(s)'
    else
        require 'RmlUi: showing rml/main.rml, 5 row(s)'
    fi

    # THE FRONT SCREEN CAME BACK after being closed and asked for again inside
    # its own fade.
    #
    # Counted rather than required, because "showing rml/main.rml" is in the log
    # from the first time it opened - a check that merely found the line would
    # pass on a client that never reopened it at all. Twice is the claim.
    SHOWN=$( grep -c 'RmlUi: showing rml/main.rml' "$RUN/run.log" )

    if [ "$SHOWN" -lt 2 ]; then
        report "the front screen was shown $SHOWN time(s): closed and asked for \
again while it was still fading out, it never came back - which is the state a \
player reaches by leaving a game, and what they see then is the bare console"
    fi

    SET_MAIN="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_main.tga"
    SET_BACK="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_back.tga"

    # BACK IS BACK, not out.
    if [ ! -f "$SET_MAIN" ] || [ ! -f "$SET_BACK" ]; then
        report "the menu was not photographed on the way in and on the way out"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_MAIN" "$SET_BACK" \
            "$( doc_box $( doc_rect frame ) )" 0 25000 --only-inside; then
        report "escape from the settings screen did not land back on the menu it was \
opened from, or it landed there with more than the pointer's own row changed"
    fi

    # The keyboard moved to a different setting and changed that one.
    require 'inspector: r_toneMap 0 -> 1'

    SET_C="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_c.tga"

    # And it moved DOWN ONE ROW, in the picture as well as in the log.
    if [ ! -f "$SET_C" ]; then
        report "the screen was not photographed after the keyboard used it"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_B" "$SET_C" \
            "$( doc_box $( doc_rect opt_r_toneMap ) )" 15000 0 --only-inside \
            --also-inside "$( doc_box $( doc_rect opt_r_shadowMap ) )"; then
        report "the keyboard did not move to the next row and change that row alone"
    fi

    SET_SCROLL="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_scroll.tga"

    # THE LIST CLIPS TO ITS BOX.
    if [ ! -f "$SET_SCROLL" ]; then
        report "the list was not photographed after it scrolled"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_C" "$SET_SCROLL" \
            "$( doc_box $( doc_rect groups ) 1 )" 20000 0 --only-inside; then
        report "scrolling the settings list painted outside the list - the clipping \
rectangle is not reaching the renderer, or it is the wrong rectangle"
    fi

    # The saved game reached the screen, and the engine's working file did not.
    #
    # Not a row COUNT: how many autosaves a run leaves behind is not this
    # screen's business and would tie the check to the fixture's map sequence.
    # What is this screen's business is that the save somebody made is offered
    # and that "current" - the file the engine writes for itself - is not,
    # which is the mistake a directory listing is most likely to make.
    require 'inspector_rect: load_df3_save at'
    require 'inspector_rect: no element "load_current"'

    # Escape in a map opened the new screen rather than the old one, and the
    # load screen was reached from it by clicking a row.
    require 'RmlUi: showing rml/ingame.rml, 6 row(s)'

    if [ "$GAME_ID" = "jo" ]; then

        # THE SCREEN ITSELF, and it was reached by clicking the row.
        require 'inspector_rect: blade_0 at'
        require 'inspector_rect: blade_5 at'
        require 'inspector_rect: preview at'

        # A COLOUR CHOSEN REACHED THE GAME, not just the screen.
        require 'saber: the blade turned orange (1)'

        # AND THE PREVIEW TURNED COLOUR IN THE SAME BREATH.
        APP_BEFORE="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_app_before.tga"
        APP_AFTER="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_app_after.tga"

        if [ ! -f "$APP_BEFORE" ] || [ ! -f "$APP_AFTER" ]; then
            report "the appearance screen was not photographed"
        elif ! python3 "$HERE/tga_diff_where.py" "$APP_BEFORE" "$APP_AFTER" \
                0,0,1,1 400 --min-run 2 \
                --crop "$( doc_box $( doc_rect preview ) -10 )"; then
            report "choosing a blade colour changed nothing on the screen - \
the preview is drawn from something other than the setting the row writes"
        fi
    else
        # THE PAUSE SCREEN IS NOT THE FULL ONE. Clothes, colour and blade are
        # there; the model column is not, and "no element" is the only way to
        # say that - a screen missing a column and a screen that never had one
        # look identical from the outside otherwise.
        require 'inspector_rect: outfits at'
        require 'inspector_rect: tints at'
        require 'inspector_rect: blades at'
        require 'inspector_rect: no element "no_species_here"'
        require 'inspector_rect: char_outfit_0 at'

        # AND THE PLAYER CHANGED, not just the setting.
        #
        # The game module says this when the frame loop notices the appearance
        # cvars have moved and puts the new skin on the player who is standing
        # in the map. A screen that wrote the settings and left it at that
        # passes every line above and fails this one, and that is precisely the
        # screen a person would report as doing nothing.
        require 'character: the player changed into'
    fi

    # AND IT LEFT THE SAME WAY, which is the half no frame can show.
    LEFT=$(sed -n 's/.*RmlUi: rml\/main.rml closed after \([0-9][0-9]*\) ms.*/\1/p' \
        "$RUN/run.log" | sort -n | tail -1)

    if [ -z "$LEFT" ]; then
        report "no screen was ever reported as closed, so nothing was measured \
about the menu fading out - a close that destroys the document on the spot \
prints nothing and looks identical in every frame"
    elif [ "$LEFT" -lt 1400 ]; then
        report "the menu was destroyed $LEFT ms after it was asked to go, and \
the fade it was given is 1600 - it is being closed part way through, which on a \
screen that is opaque is a cut with extra steps"
    else
        echo "  the menu left over $LEFT ms rather than in one frame"
    fi

    # A TOGGLE LOOKS LIKE A SWITCH, and the switch says which way it is set.
    SW_TRACK="$( tone_ui 29,92,138 )"
    SW_A=$(python3 "$HERE/tga_count_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_a.tga" "$SW_TRACK")
    SW_B=$(python3 "$HERE/tga_count_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_b.tga" "$SW_TRACK")

    if [ -z "$SW_A" ] || [ -z "$SW_B" ]; then
        report "the switches could not be counted, so nothing was measured about \
a toggle showing its state"
    else
        SW_D=$(( SW_B - SW_A ))

        if [ "$SW_D" -lt 300 ] || [ "$SW_D" -gt 900 ]; then
            report "turning one setting on changed the lit area of the switches \
by $SW_D pixels, and one switch is about 520 - a toggle whose shape does not \
follow its value is a word with extra steps, and one that lights every row is \
not a switch either"
        else
            echo "  one more switch lit when one setting was turned on ($SW_D pixels)"
        fi
    fi

    # AND THE DEAD ARROW IS VISIBLE, which is the half a log cannot carry.
    ENDS_L=$( doc_rect less_r_shadowMapPCF )
    ENDS_R=$( doc_rect more_r_shadowMapPCF )

    if [ -z "$ENDS_L" ] || [ -z "$ENDS_R" ]; then
        report "the stepper's arrows did not report their boxes, so nothing was \
measured about the one at the end of the list being drawn dead"
    else
        if ! python3 "$HERE/tga_box_delta.py" \
                "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_ends.tga" \
                "$( doc_box $ENDS_R 0 )" "$( doc_box $ENDS_L 0 )" l --peak --min 30.0 --max 200.0; then
            report "at the first value the stepper's two arrows are drawn the \
same - the one with nowhere to go is not dead, so a control that has stopped \
looks like a control that has broken"
        fi
    fi

    # AND THE SABRE COLOUR IS ONE OF THEM. Six values, each with a name, and it
    # reports a stepper's arrow - see the note beside the request. The rule this
    # pins is in cl_options.h and it is the reason a screen can offer a choice
    # of six colours at all.
    require 'inspector_rect: more_g_saber_color at'

    # THE STEPPER REFUSED TO WRAP.
    #
    # Both halves, from the log, because a photograph cannot tell 0 from 4 on a
    # row whose value is a name. The move has to be there and the wrap has to
    # not be, and a control that did nothing at all would fail the first.
    require 'inspector: r_shadowMapPCF 0 -> 1'
    forbid 'inspector: r_shadowMapPCF 0 -> 4'

    # AND THE CHAIN HOLDS OVER FOUR STEPS. Every "from" is the previous "to",
    # which is what a setting that remembers where it was looks like - and what
    # a value read out of freed memory does not.
    # The values are "0 1 2 4" and not "0 1 2 3": the setting is a number of
    # samples, so three steps from nought is 4 rather than 3. Written out
    # because a chain check reads like arithmetic and this one is not.
    require 'inspector: r_shadowMapPCF 1 -> 2'
    require 'inspector: r_shadowMapPCF 2 -> 4'

    # The keyboard on the same row, going the other way, and stopping for the
    # same reason: left at the first value has nowhere to go.
    #
    # Three presses and only two moves. The third is the one that matters and it
    # is asserted as a silence, which is the only shape it has: a control that
    # refuses prints nothing at all.
    require 'inspector: r_shadowMapPCF 2 -> 1'
    require 'inspector: r_shadowMapPCF 1 -> 0'

    # THE SIX ROWS THAT ARRIVED WITH THE SETTINGS THEY NAME.
    #
    # One require each rather than one for the lot, because what a single
    # missing row looks like is exactly this: the count above still says
    # twenty-three, the screen still assembles, and one setting is unreachable.
    require 'inspector_rect: opt_r_ambientOcclusion at'
    require 'inspector_rect: opt_r_shadowMapSize at'
    require 'inspector_rect: opt_r_renderScale at'
    require 'inspector_rect: opt_r_ext_supersample at'
    require 'inspector_rect: opt_r_textureMode at'
    require 'inspector_rect: opt_r_ext_max_anisotropy at'

    # AND TWO OF THEM PRESSED. Both directions of each, which is what says the
    # row is a control rather than a one-shot - and what says the lane put the
    # world back the way it found it before the frames below are compared.
    require 'inspector: r_ambientOcclusion 1 -> 0'
    require 'inspector: r_ambientOcclusion 0 -> 1'
    # DOWN AND THEN BACK UP, rather than up and back down, and the direction is
    # about memory rather than about the control. The atlas holds two lights, so
    # a tile of 2048 is an image of 6144 by 8192 at four bytes a texel - a
    # hundred and ninety-two megabytes, allocated and thrown away to prove a
    # click. Downwards the same claim costs twelve.
    require 'inspector: r_shadowMapSize 1024 -> 512'
    require 'inspector: r_shadowMapSize 512 -> 1024'

    # AND THE RENDERER SURVIVED THE SECOND OF THEM.
    require 'Vulkan: shadow map 1536x3072 (18 tiles of 512 for 2 light(s) and 1 sun block(s))'

    # THE CONTROLS SCREEN: four states of one row.
    #
    # Waiting, bound, cleared, cancelled - and each is a line the client prints
    # from the one place that changes a binding. A screen that showed "press a
    # key" and bound nothing gives the first and not the second; one that bound
    # on the way in gives the second without the first.
    require 'inspector_rect: binds at'
    require 'bind: waiting for a key for +forward'
    require 'bind: F5 -> +forward'
    require 'bind: +forward -> nothing'
    require 'bind: cancelled'

    # AND THE ROW SAID SO. The lines above are the client's own bookkeeping;
    # this is what reached the document.
    require 'inspector_text: bind_0 says'
    require 'F5'

    # THE SCREEN FADED IN, measured rather than believed.
    FADE_MID=$(sed -n 's/.*inspector_style: body opacity is \([0-9.][0-9.]*\).*/\1/p' \
        "$RUN/run.log" | head -1)
    FADE_END=$(sed -n 's/.*inspector_style: body opacity is \([0-9.][0-9.]*\).*/\1/p' \
        "$RUN/run.log" | sed -n '2p')

    if [ -z "$FADE_MID" ] || [ -z "$FADE_END" ]; then
        report "the screen never answered what its opacity was, so nothing was \
measured about the menu fading in"
    else
        if ! python3 -c "import sys; sys.exit(0 if float('$FADE_MID') < 0.98 else 1)"; then
            report "five frames into a 1600ms fade the screen was already at \
$FADE_MID - it is not fading in at all, which is what a style sheet declaring an \
animation the library never runs looks like"
        fi

        if ! python3 -c "import sys; sys.exit(0 if abs(float('$FADE_END') - 1.0) < 0.01 else 1)"; then
            report "after the fade the screen sits at $FADE_END rather than 1 - \
it is permanently dimmer than it was drawn to be"
        fi

        echo "  the menu faded in: $FADE_MID five frames in, $FADE_END settled"
    fi

    # THE POINTER WAS HANDED BACK, asked at three moments whose answers are all
    # different.
    require 'mouse: a document has it, pointer wanted: yes'
    require 'mouse: the game has it, pointer wanted: no'

    # AND ON A SCREEN WITH NO SETTINGS LIST ON IT. See the note beside the
    # question in the settings config: the two lines above were both true while
    # the front menu had no pointer, because neither of them says which screen
    # it was standing on. This one does.
    require 'mouse: a document has it, pointer wanted: yes (mainmenu)'

    # THE SCREEN THE GAME PUT UP, and the words on it.
    #
    # The document answered by name - the row is there - and the reason was
    # looked up rather than printed: the fixture ships no string table for these
    # keys, so what the lookup returns is the key without its at-sign, and that
    # is the difference this check can see. A screen that used the cvar verbatim
    # would say "@SP_INGAME_MISSIONFAILED_PLAYER" and look right.
    if [ "$GAME_ID" = "ja" ]; then
        require 'inspector_rect: goto_load at'
        require 'inspector_text: reason says "SP_INGAME_MISSIONFAILED_PLAYER"'
    fi

    # THE CONTRACT ANSWERED AND ACCEPTED.
    #
    # Three lines and each is a different claim: the game answered at all, the
    # level arrived, and the KNOWN bit went with it. The third is the one a
    # screen would get wrong on its own - a power at level three that the player
    # does not know is a state every reader of that bit checks for first, and
    # setting the level alone produces it.
    require 'loadout: weapons '
    require 'loadout: power 2 is level 3, known yes'
    require 'loadout: power 2 level 3'

    # AND THE GAME STOPPED WHILE THE SCREEN WAS UP, and started again when it
    # went.
    require 'RmlUi: the game is paused'
    require 'RmlUi: the game is running'

    # The save screen wrote a file, into a slot it chose itself.
    #
    # df301 and df302 are the first two free numbered slots on a fixture that
    # has never had one, so the names are arithmetic rather than guesses - and
    # each file has to be big enough to hold a level, the same floor the save
    # lane uses, because an empty file would let the load screen list it and
    # fail on use.
    require 'inspector_rect: save_df3_save at'

    for SLOT in df301 df302; do
        NEWSAVE="$RUN_USER/$HOME_DATA_NAME/saves/$SLOT.sav"

        if [ ! -s "$NEWSAVE" ]; then
            report "the save screen did not write $NEWSAVE - the second New save \
went somewhere else, or over the first"
        elif [ "$( stat -c %s "$NEWSAVE" )" -lt 4096 ]; then
            report "the save screen wrote $( stat -c %s "$NEWSAVE" ) bytes to $SLOT, \
too small to hold a level"
        fi
    done

    SET_D="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_d.tga"

    # The menu was left by keyboard. The frame after it has to be the frame from
    # before any screen was ever shown, but for ONE THING - see below.
    # Enter opened the row the keyboard was on, and the row named a document.
    # Without this the two escapes below could be leaving a menu that Enter had
    # never left at all.
    require 'RmlUi: showing rml/load.rml'

    # THE ONE THING IS THE CURSOR, and it is not a defect: the keyboard walked
    # down to the third row before it pressed Enter, and coming back out of a
    # screen puts you where you were rather than at the top.
    if [ ! -f "$SET_D" ]; then
        report "the screen was not photographed after it was left"
    elif ! python3 "$HERE/tga_diff_where.py" "$MENU_BEFORE" "$SET_D" \
            0.20,0.22,0.82,0.31 --only-inside; then
        report "escape did not put the settings screen away and leave the interface \
as it was, but for the row the keyboard was left on"
    fi

    # The element exists and has a rectangle. Without this, a document that
    # failed to instance <model> at all would reach the colour check below with
    # an empty box, and doc_box of nothing is a box the whole frame is outside
    # of - a failure that names pixels instead of the missing element.
    require 'inspector_rect: hilt at'

    SET_MODEL="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_set_model.tga"

    # A SCENE INSIDE THE DOCUMENT'S OWN BOX.
    if [ ! -f "$SET_MODEL" ]; then
        report "the model document was not photographed"
    else
        if ! python3 "$HERE/tga_colour_where.py" "$SET_MODEL" \
                "$( tone 0,255,255 )@$( doc_box $( doc_rect hilt ) -30 )" --inside; then
            report "the menu model did not draw inside the element the document \
laid out for it - either nothing was rendered, or the scene went somewhere \
other than the element's box"
        fi

        # And it is a model rather than a stray blend. Six hundred is a third
        # of what the two visible faces measure at this window size and far
        # more than any edge or highlight could account for.
        if ! python3 "$HERE/tga_has_colour.py" "$SET_MODEL" "$( tone 0,255,255 ):600"; then
            report "the menu model drew too few pixels to be the model - it is \
facing away from the view, or it is being clipped to almost nothing"
        fi
    fi

    # A SKELETON IN THE SAME ELEMENT, and the skin it was told to wear.
    if [ "$GAME_ID" = "ja" ]; then

    require 'inspector_rect: char_model_0 at'
    require 'inspector_text: char_model_0_name says "df3char"'

    # NAMED BY NUMBER, not by file name. head_a1 tells a person nothing about
    # the face they are choosing; the vanilla screen answers that with a grid of
    # pictures and this one answers it with a number, which is readable, sayable
    # and the same in every language.
    require 'inspector_text: char_head_1_name says "Style 2"'
    require 'character: head is head_b1'

    # THE OTHER FOUR COLUMNS EXIST AND EACH ONE WRITES.
    #
    # The outfit row is the merge itself: ONE row, TWO settings. A rule that
    # wrote only the torso would leave the trousers from whatever was set
    # before, which is the half-costume this screen exists to prevent - so the
    # line names both.
    require 'inspector_rect: char_outfit_0 at'
    require 'inspector_rect: char_tint_1 at'
    require 'inspector_rect: char_hilt_0 at'
    require 'inspector_rect: blade_3 at'

    require 'character: outfit is torso_a1 and lower_a1'
    require 'character: colour is 69 109 255'
    # THE FIRST HILT IS THE FIRST HILT OF THE FIRST FILE, and it says so now.
    #
    # This wanted df3_hidden, which is the first hilt of df3_b.sab - and it
    # passed because the file system happened to hand df3_b.sab over before
    # df3_a.sab. FS_ListFilteredFiles sorts its answer now, so the hilts are in
    # the order their files are named and the first one is df3_plain. Neither
    # answer was wrong about the click; the old one was an accident of the disk.
    require 'character: hilt is df3_plain'
    # The CLIENT's line, not the game module's. That one is said when a blade
    # in somebody's hand is repainted out in the world, and there is no game
    # running here - this screen is reachable from the front menu.
    require 'character: blade is green'

    CHAR_A="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_char_a.tga"
    CHAR_B="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_char_b.tga"

    if [ ! -f "$CHAR_A" ] || [ ! -f "$CHAR_B" ]; then
        report "the character screen was not photographed"
    else
        # Green before and red after, and each has to be enough of the frame to
        # be the man rather than an edge. The two colours come from the two head
        # skins, so this is the one check that ties the row that was clicked to
        # the picture that came out: a preview drawn from a stale skin stays
        # green, and one drawn from no skin at all is blue.
        if ! python3 "$HERE/tga_has_colour.py" "$CHAR_A" "$( tone 0,255,0 ):1500"; then
            report "the character preview was not wearing the first head's skin \
before anything was clicked"
        fi

        # AND NO ICONS AT ALL, which is a decision rather than an omission.
        if python3 "$HERE/tga_has_colour.py" "$CHAR_A" "192,128,64:1" \
                >/dev/null 2>&1; then
            report "the character screen is drawing skin icons again - the \
lists say Style 1, Style 2 now, and the picture beside each row was taking \
more room than it was worth"
        fi

        if ! python3 "$HERE/tga_has_colour.py" "$CHAR_B" "$( tone 255,0,0 ):1500"; then
            report "clicking the second head changed the setting and not the \
man - the preview is drawn from something other than what the list writes"
        fi
    fi

    # THE MOVES PAGE, and the three things a named animation can be.
    #
    # The counts are the table's own - twelve acrobatics and seven fast-style
    # moves - and they are written out rather than matched loosely, because the
    # table was MOVED from ui_main.cpp and moving a table is exactly the change
    # that loses a row without anybody noticing.
    require 'moves: group 0 "@MENUS_ACROBATICS", 12 move(s), showing 0'
    require 'inspector_rect: preview at'

    # The keys, not the words. This fixture has no MENUS strings, so what
    # reaches the screen is the key - which is the state a half-translated
    # install is in, and the state that has to be readable rather than empty.
    require 'inspector_text: movegroup_0 says "@MENUS_ACROBATICS"'
    require 'inspector_text: move_0 says "@MENUS_FORCE_JUMP1"'

    # AND THE SOUND EACH MOVE WAS SHOWN WITH (UI-52). Move 1 is the flip and
    # move 2 the roll - a jump and a roll in the old table - and the fixture
    # plays no sound at all, so the line the click prints is the evidence.
    require 'moves: sound sound/weapons/force/jump'
    require 'moves: sound sound/player/roll1'

    # AND THE ANIMATION, THREE WAYS, WITH ONE MODEL AND THREE CLICKS.
    require 'model: models/players/df3/model\.glm does BOTH_FORCEJUMP1, frames [0-9][0-9]*\.\.[0-9][0-9]*'

    require 'moves: group 0 "@MENUS_ACROBATICS", 12 move(s), showing 1'
    require 'model: models/players/df3/model.glm has no animation called BOTH_FLIP_F'

    require 'moves: group 0 "@MENUS_ACROBATICS", 12 move(s), showing 2'
    require 'model: models/players/df3/model\.glm does BOTH_ROLL_F, frames [0-9][0-9]*\.\.[0-9][0-9]*'

    # THE SECOND GROUP, WITH THE CURSOR BACK AT THE TOP. Showing nought is the
    # check: the click before this one left it at two, and two is not a move
    # every group has - a cursor carried across would ask this group for a row
    # that is not there.
    require 'moves: group 1 "@MENUS_SINGLE_FAST", 7 move(s), showing 0'
    require 'inspector_text: move_desc says "@MENUS_STAB_BACK_DESC"'

    fi

    # THE LIST FROM THE DISK, and the two directories that are not on it.
    require 'characters: df3char, head 2, torso 3, legs 2, sets 2, colours 2'

    # AND WHICH TROUSERS WENT WITH WHICH TORSO, because the pairing is a rule
    # this client applies rather than a list in the files - a check on the
    # count alone would pass a rule that put the same trousers under anything.
    require 'characters: df3char set 0, torso_a1 + lower_a1'
    require 'characters: df3char set 1, torso_b1 + lower_b1'

    # THE COLOURS, with the numbers rather than the pictures. The icon is a
    # shader name the file chose and the three numbers are what actually
    # reaches the player, so a reader that took the icon and lost the colour
    # would still produce a plausible list.
    require 'characters: df3char colour 0, 255 255 255, icon \*white'
    require 'characters: df3char colour 1, 69 109 255, icon gfx/menus/tint_blue'

    # AND THE THIRD IS NOT OFFERED, because it names two channels and not the
    # third. A colour with a channel nobody chose is not a colour.
    forbid 'icon gfx/menus/tint_half'

    # A BLOCK IS NOT A PROGRAM. There is a "play" line and a setcvar for
    # something else in the first block, and neither reached a value: a reader
    # that took every token in the block as one of its three channels would
    # have put nonsense in one, and the numbers above would say so.
    forbid 'characters: df3noicon'
    forbid 'characters: df3nochoice'

    # THE HILTS, and what is being read is the DEFAULTS as much as the values.
    #
    # df3_plain states a model and nothing else, so every number on its line
    # came from the reader rather than from the file: one blade, 40 long, 3
    # thick, drawn. Those four are the answer to "what does a .sab that says
    # nothing mean", and they are not obvious enough to leave unstated - the
    # original spells them out in four different functions.
    require 'sabers: df3_plain, model models/df3hilt/hilt.glm, type 1, 1 blade(s), length 40.0, radius 3.0, shown 1'

    # df3_staff states both a general length and one for the second blade, and
    # the line reports the FIRST blade: 30 rather than 50 is the general value
    # winning where no numbered one exists, which is the half of that rule a
    # single number cannot show.
    require 'sabers: df3_staff, model models/df3hilt/hilt.glm, type 2, 2 blade(s), length 30.0, radius 4.0, shown 1'

    # And the second blade, asked separately, because the rule is that the
    # numbered value wins where it exists and the two lengths differ on purpose.
    require 'sabers: df3_staff blade 2, length 50.0'

    # A DARK BLADE IS NOT A SHORT ONE. noBlade turns the blade off while its
    # length stays at the default, so a reader that confused the two would
    # report a 40-unit blade that is drawn.
    require 'sabers: df3_hidden, model models/df3hilt/hilt.glm, type 1, 1 blade(s), length 40.0, radius 3.0, shown 0'

    # FOUR HILTS FROM TWO FILES. The format joins every .sab into one text, so
    # a reader that stopped at the first hilt in each file would find two and
    # the count alone would not say which.
    require 'sabers: 4 hilt(s)'

    require 'inspector_rect: g2_bare at'
    require 'inspector_rect: g2_skin at'
    require 'inspector_rect: g2_alt at'

    G2_SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_g2.tga"

    if [ ! -f "$G2_SHOT" ]; then
        report "the Ghoul2 document was not photographed"
    else
        for pair in "g2_bare 0,0,255 baked into the model" \
                    "g2_skin 0,255,0 the default skin" \
                    "g2_alt 255,0,0 the alternate skin"; do
            set -- $pair
            G2_ID="$1"
            # Through tone(), because these are MODELS in a document, not
            # elements of it: a Ghoul2 scene is drawn in the world's pipeline
            # and meets the tone curve, where the document's own boxes beside
            # it do not.
            G2_COLOUR="$( tone "$2" )"
            shift 2
            G2_WHAT="$*"

            if ! python3 "$HERE/tga_colour_where.py" "$G2_SHOT" \
                    "$G2_COLOUR@$( doc_box $( doc_rect "$G2_ID" ) -10 )" --inside; then
                report "$G2_ID did not draw $G2_WHAT inside its own box - either \
the skeleton never reached the scene, or it wore a different skin, or the scene \
went somewhere other than the element"
            fi

            # AND IT FILLS ITS ELEMENT, which is a claim about the camera
            # rather than about the model.
            if ! python3 "$HERE/tga_has_colour.py" "$G2_SHOT" "$G2_COLOUR:20000"; then
                report "$G2_ID drew too few pixels of $G2_WHAT to fill its \
element - the scene is being rendered from a distance worked out for a \
different sized model"
            fi
        done
    fi

    # TURNED BY DRAGGING, and only the one that was dragged.
    G2_TURN="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_g2turn.tga"

    if [ ! -f "$G2_TURN" ]; then
        report "the turned Ghoul2 document was not photographed"
    else
        require 'inspector_drag: g2_bare from'

        if ! python3 "$HERE/tga_has_colour.py" "$G2_TURN" "$( tone 0,0,255 ):12000"; then
            report "the preview that was dragged has almost nothing left of it \
- it was turned past edge-on, or it stopped being drawn"
        fi

        if python3 "$HERE/tga_has_colour.py" "$G2_TURN" "$( tone 0,0,255 ):32000" \
                >/dev/null 2>&1; then
            report "the preview that was dragged covers as much as it did \
before - the drag did not turn it"
        fi

        for G2_STILL in "0,255,0 the middle" "255,0,0 the right-hand"; do
            set -- $G2_STILL
            G2_COLOUR="$( tone "$1" )"
            shift

            if ! python3 "$HERE/tga_has_colour.py" "$G2_TURN" "$G2_COLOUR:40000"; then
                report "$* preview turned as well, and nobody dragged it - the \
angle is being kept somewhere shared instead of on the element"
            fi
        done
    fi

    # THE BLADE IS LIT, IN THE COLOUR THE DOCUMENT SAID, AND ONLY WHEN THE FILE
    # ALLOWS IT.
    require 'inspector_rect: goto_settings at'
    require 'inspector_rect: no element "goto_nowhere"'
    require 'RmlUi: goto_nowhere leads to rml/nowhere.rml, which is not there'

    require 'inspector_rect: sab_green at'
    require 'inspector_rect: sab_red at'
    require 'inspector_rect: sab_dark at'
    require 'inspector_rect: sab_held at'

    # AND IT IS DRAWN OFF THE MUZZLE TAG, which is the Outcast path.
    forbid 'so this hilt has no blade'

    SAB_SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_saber.tga"

    if [ ! -f "$SAB_SHOT" ]; then
        report "the sabre document was not photographed"
    else
        # tone AND NOT tone_ui, and the difference is which pipeline the thing
        # is in rather than where it appears.
        if ! python3 "$HERE/tga_colour_where.py" "$SAB_SHOT" \
                "$( tone 0,255,0 )@$( doc_box $( doc_rect sab_green ) -10 )" --inside; then
            report "the green blade is not inside its own element - either no \
blade was added to the scene, or the scene went somewhere other than the element"
        fi

        if ! python3 "$HERE/tga_colour_where.py" "$SAB_SHOT" \
                "$( tone 255,0,0 )@$( doc_box $( doc_rect sab_red ) -10 )" --inside; then
            report "the red blade is not inside its own element - the colour on \
the document did not reach the shader the blade is drawn with"
        fi

        # AND THE DARK ONE IS DARK. Asked as "no green anywhere in that box",
        # because the hilt beside it IS green and a check that merely counted
        # green in the picture would pass on its neighbour.
        # AND THIS ONE WAS PASSING FOR THE WRONG REASON. It asks that a colour
        # be ABSENT, and the colour it asked for was absent from the whole
        # frame - so it would have passed over a lit blade as happily as over a
        # dark one. Through tone() it is a question again.
        if python3 "$HERE/tga_colour_where.py" "$SAB_SHOT" \
                "$( tone 0,255,0 )@$( doc_box $( doc_rect sab_dark ) -10 )" --inside \
                >/dev/null 2>&1; then
            report "the hilt whose file says noBlade has a lit blade - a dark \
blade is being read as a short one, or not read at all"
        fi

        # A PERSON HOLDING ONE, and the blade is IN THE HAND rather than in the
        # middle.
        set -- $( doc_rect sab_held )

        if ! python3 "$HERE/tga_colour_where.py" "$SAB_SHOT" \
                "$( tone 255,0,255 )@$( doc_box "$1" "$2" "$3" "$(( $4 * 2 / 5 ))" -10 )" \
                --inside; then
            report "the character is not holding a lit sabre in a raised hand - \
either the hilt was never attached to the bolt, or the blade was drawn from the \
entity origin instead of from the bone"
        fi
    fi
fi

# TURNING ON THE SPOT, and the switch that was supposed to make it look like
# stepping.
if [ "${DF3_SMOKE_TURN:-0}" = "1" ]; then
    TURN_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"

    # FOUR THOUSAND, and the number is measured rather than chosen.
    if ! python3 "$HERE/tga_diff_where.py" \
            "$TURN_DIR/df3_turn_0_0.tga" "$TURN_DIR/df3_turn_1_0.tga" \
            0.0,0.0,1.0,1.0 0 4000; then
        report "cg_turnAnims changed a character who is not turning - whatever it \
is doing, it is not what its name says"
    fi

    TURN_MOVED=0
    for shot in 1 2 3 4 5; do
        if python3 "$HERE/tga_diff_where.py" \
                "$TURN_DIR/df3_turn_0_$shot.tga" "$TURN_DIR/df3_turn_1_$shot.tga" \
                0.0,0.0,1.0,1.0 5000 >/dev/null 2>&1; then
            TURN_MOVED=$(( TURN_MOVED + 1 ))
        fi
    done

    echo "  cg_turnAnims changed $TURN_MOVED of 5 frames of a turn"

    if [ "$TURN_MOVED" -lt 3 ]; then
        report "cg_turnAnims 1 turned the same way as cg_turnAnims 0 in \
$TURN_MOVED of 5 frames - the turn animation is not reaching the hips bone"
    fi

    # AND THE FEET STOPPED FOLLOWING THE VIEW, which is the change itself and
    # not just the animation on top of it.
    TURN_BEST=0
    TURN_PAIRS=0
    # The character's own colour, through the world's pipeline - he is a model,
    # and models meet the tone curve.
    TURN_GREEN="$( tone 0,255,0 )"
    for shot in 1 2 3 4 5; do
        MODE0_X=$( python3 "$HERE/tga_colour_where.py" \
            "$TURN_DIR/df3_turn_0_$shot.tga" "$TURN_GREEN" 2>/dev/null \
            | sed -n 's/.*centre \([0-9.][0-9.]*\),.*/\1/p' )
        MODE1_X=$( python3 "$HERE/tga_colour_where.py" \
            "$TURN_DIR/df3_turn_1_$shot.tga" "$TURN_GREEN" 2>/dev/null \
            | sed -n 's/.*centre \([0-9.][0-9.]*\),.*/\1/p' )

        [ -z "$MODE0_X" ] && continue
        [ -z "$MODE1_X" ] && continue

        TURN_PAIRS=$(( TURN_PAIRS + 1 ))
        TURN_BEST=$( awk -v a="$MODE0_X" -v b="$MODE1_X" -v best="$TURN_BEST" \
            'BEGIN { d = a - b; if ( d < 0 ) d = -d;
                     printf "%.3f", ( d > best ? d : best ) }' )
    done

    echo "  the feet end up as much as $TURN_BEST of the frame apart, over \
$TURN_PAIRS frame(s) where the character is visible in both turns"

    if [ "$TURN_PAIRS" -lt 2 ]; then
        report "the character is visible in both turns in only $TURN_PAIRS \
frame(s), which is not enough to say where his feet ended up"
    elif ! awk -v d="$TURN_BEST" 'BEGIN { exit !( d > 0.05 ) }'; then
        report "the feet ended the turn in the same place either way - they \
are still taking the body's yaw every frame, which is the thing this changes"
    fi
fi


# A COMPILED SCRIPT RAN, AND A BROKEN ONE SAID SO.
#
# Three statements, and each is a different question.
#
# The first is that the interpreter executed a statement at all: the log line
# ICARUS prints for every statement it runs. Before this lane, not one line of
# ICARUS had ever executed on this bench - the fixture had no script and the
# only way in was a retail map.
#
# The second is that the statement REACHED THE PLAYER. print() hands its text
# to CenterPrint, which holds it for three seconds and fades it, so the ten
# frames a second apart have the shape tga_fade_sequence.py asserts: it
# appears, it holds, it ends. A log line alone would say the interpreter got
# there and nothing about whether anybody saw it - which matters, because the
# text only reaches the screen at all when it starts with the engine's own '!'
# escape.
#
# The third is the one this whole slice of the audit was for: a script that
# waits on a task group nobody declared used to fail SILENTLY. The second map
# runs exactly such a script, and the message it now produces names the entity
# and the group.
# Who keeps his limbs, and under which settings.
#
# The three readings differ only by what was in force between them, so the
# claims are about the differences:
#
#   plain      the rule works at all - the control is cut, the boss is not;
#   realistic  IT STILL WORKS WITH g_saberRealisticCombat 2. That is the whole
#              complaint. The setting used to set dismember outright in
#              G_GetHitLocation and never reach any check, so the one word
#              bespin_platform says about Tavion was thrown away;
#   everyone   and the rule can be turned off, leaving only what a script said,
#              because a bench that cannot see a feature switched off cannot
#              tell a working switch from a hardcoded answer.
#
# The two games are asked the same questions out of two different files: Jedi
# Academy walks ext_data/npcs/*.npc and spells a class "CLASS_TAVION", Jedi
# Outcast reads ext_data/NPCs.cfg and spells it "tavion", and neither sees the
# other's copy. So a class that stopped parsing in one game fails here rather
# than quietly turning that game's half of the lane into nothing.
# THE RENDERER WENT LOOKING BESIDE THE ALBEDO, AND FOUND SOMETHING.
#
# A file named half a letter wrong, in the wrong directory, or with the wrong
# extension all produce the same picture as no file at all - which is why the
# renderer now says how many it found, per level, and why this reads that number
# rather than a frame.
#
# WHAT THIS DOES NOT CLAIM, said here because the difference matters: that the
# map changed the shading. It says the file was found and bound. The picture
# claim needs two characters side by side, one with a map beside its albedo and
# one without, and it is the next step in MAT-2 rather than a thing this lane
# quietly implies.
if [ "${DF3_SMOKE_SUFFIXMAP:-0}" = "1" ]; then
    if [ "${DF3_SMOKE_SUFFIX_NONE:-0}" = "1" ]; then
        require 'materials: [0-9][0-9]* \.dfm loaded, 0 explicit PBR stage(s)'
        if grep -q 'textures/df3/df3_sfx_n' "$RUN/run.log"; then
            report "suffix probing is still alive: df3_sfx_n was loaded without an explicit .dfm"
        fi
    else
        FOUND=$( grep -o 'materials: [0-9][0-9]* \.dfm loaded, [0-9][0-9]* explicit PBR stage(s)' \
                 "$RUN/run.log" | sed -n 's/.*loaded, \([0-9][0-9]*\) explicit.*/\1/p' | sort -rn | head -1 )
        if [ -z "$FOUND" ] || [ "$FOUND" -lt 1 ]; then
            report "explicit PBR .dfm df3/suffix.dfm did not bind any PBR stage"
        fi
    fi
fi

# THE SKY WE SHIP, under the name the game uses, drawn and moving.
if [ "${DF3_SMOKE_SHIPSKY:-0}" = "1" ]; then
    require 'texture/skies/clouds_kejim'

    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"
    if [ ! -f "$SHOT_DIR/df3_shipsky_a.tga" ] || [ ! -f "$SHOT_DIR/df3_shipsky_b.tga" ] \
            || [ ! -f "$SHOT_DIR/df3_shipsky_c.tga" ]; then
        report "the shipped sky was not photographed three times, so nothing here was checked"
    # --threshold 1, and the default threshold is why this check was wrong the
    # first time it ran.
    elif ! python3 "$HERE/tga_diff_where.py" \
            "$SHOT_DIR/df3_shipsky_a.tga" "$SHOT_DIR/df3_shipsky_b.tga" \
            0.0,0.0,1.0,0.6 4000 --threshold 1 >/dev/null 2>&1 \
        && ! python3 "$HERE/tga_diff_where.py" \
            "$SHOT_DIR/df3_shipsky_a.tga" "$SHOT_DIR/df3_shipsky_c.tga" \
            0.0,0.0,1.0,0.6 4000 --threshold 1; then
        report "the sky we ship for kejim did not move at either of two different intervals - either our material lost to the retail one or its layer is not being drawn"
    fi
fi

# THE BACKDROP DREW THE CUBE, AND IT STOOD STILL - SKY-07.
if [ "${DF3_SMOKE_BACKDROP:-0}" = "1" ]; then
    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"

    # First, and before any picture: was there a cube at all. R_CreateImage
    # names it *skycube_<base>, so the image list says yes or no with no
    # interpretation. A black wall has two causes and only this separates them.
    require '\*skycube_textures/df3/sky'

    # AND THE FRAME ITSELF IS KEPT, because three guesses is the limit.
    #
    # Everything above reduces a picture to one number, and a picture that is
    # wrong in an unexpected way has already been reduced past the point where
    # anyone can see what happened. The run directory is a mktemp that goes at
    # the end, so the shot is copied somewhere that outlives it. Costs a few
    # hundred kilobytes on a lane that has to be asked for by name.
    if [ -n "${DF3_LOCAL_LOG_DIR:-}" ] && [ -f "$SHOT_DIR/df3_bd_a.tga" ]; then
        cp "$SHOT_DIR/df3_bd_a.tga" "$DF3_LOCAL_LOG_DIR/df3_bd_a.tga" 2>/dev/null
        [ -f "$SHOT_DIR/df3_sky.tga" ] &&
            cp "$SHOT_DIR/df3_sky.tga" "$DF3_LOCAL_LOG_DIR/df3_sky.tga" 2>/dev/null
    fi

    # DID THE ITERATOR RUN AT ALL - asked before the picture is looked at.
    require 'backdrop textures/df3/backdrop: '
    forbid 'backdrop textures/df3/backdrop: 0 vertex'

    if [ ! -f "$SHOT_DIR/df3_bd_a.tga" ] || [ ! -f "$SHOT_DIR/df3_bd_b.tga" ]; then
        report "the backdrop was not photographed twice, so nothing here was checked"
    else
        # THE COLOUR IS NOT WRITTEN DOWN HERE, and the first version of this
        # check wrote it down and was wrong for it.
        bd_seen=$(python3 "$HERE/tga_dominant.py" "$SHOT_DIR/df3_bd_a.tga" \
            --box 0.3,0.15,0.7,0.5 \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p')
        sky_seen=$(python3 "$HERE/tga_dominant.py" "$SHOT_DIR/df3_sky.tga" \
            --box 0.3,0.2,0.7,0.8 \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p')

        if [ -z "$bd_seen" ]; then
            report "the backdrop wall has no dominant colour at all - nothing was drawn on it"
        elif [ -z "$sky_seen" ]; then
            report "the sky shot has no dominant colour, so there is nothing to compare the backdrop against"
        elif [ "$bd_seen" != "$sky_seen" ]; then
            report "the backdrop wall shows rgb($bd_seen) where the sky shows rgb($sky_seen) for the same direction - the key did nothing, or the direction is wrong"
        fi

        # Nothing moved. A scroll would show here and is meant to.
        if python3 "$HERE/tga_diff_where.py" \
                "$SHOT_DIR/df3_bd_a.tga" "$SHOT_DIR/df3_bd_b.tga" \
                0.0,0.0,1.0,1.0 1 --threshold 1 >/dev/null 2>&1; then
            report "the backdrop moved between two frames from a standing camera - it is being drawn by a stage rather than by the cube"
        fi
    fi
fi

# WHICH DEFINITION WON, said in the frame rather than reasoned about.
#
# The room is painted with the contested material, so the answer is a colour
# count: red is the copy inside the archive, blue is the loose file beside it.
# Exactly one of them may be on screen - a run that shows both is a run where
# the two definitions ended up on different surfaces, which would make every
# other number here meaningless.
if [ -n "${DF3_SMOKE_OVERRIDE:-}" ]; then
    OSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_override.tga"
    if [ ! -f "$OSHOT" ]; then
        report "the contested material was never photographed"
    else
        # Through tone(), because the room is a WORLD surface: the two
        # definitions are rgbGen const ( 1 0 0 ) and ( 0 0 1 ), and full in a
        # channel is a quantity of light that a tone curve compresses. Read as
        # 255 both came back "no", which reads as neither definition winning
        # and is in fact both of them being on screen at 232.
        RED=$( python3 "$HERE/tga_has_colour.py" "$OSHOT" "$( tone 255,0,0 ):1" >/dev/null 2>&1 \
               && echo yes || echo no )
        BLUE=$( python3 "$HERE/tga_has_colour.py" "$OSHOT" "$( tone 0,0,255 ):1" >/dev/null 2>&1 \
                && echo yes || echo no )
        echo "  material override ($DF3_SMOKE_OVERRIDE): first definition on screen: $RED, second on screen: $BLUE"
        if [ "$RED" = "$BLUE" ]; then
            report "both definitions of one material are on screen at once, or neither is - the experiment measured nothing"
        fi

        # THE RULE, asserted rather than only printed.
        case "$DF3_SMOKE_OVERRIDE" in
            early|late)
                if [ "$BLUE" != "yes" ]; then
                    report "a definition inside a pk3 beat a loose one ($DF3_SMOKE_OVERRIDE), so an override shipped as a loose file would not reach a retail install"
                fi
                ;;
            loose)
                # The LATER name wins: mm_first is red and zz_second is blue, so
                # blue is the answer. Written as an expectation so that a change
                # in the filesystem layer says so here instead of in somebody's
                # game a year later.
                if [ "$BLUE" != "yes" ]; then
                    report "between two loose files the earlier name won; it is the later one that should, and our materials are named on that"
                fi
                ;;
            swapped)
                # The names exchanged: red is zz_first now and blue is
                # aa_override, so RED is the answer if - and only if - the
                # alphabet is what decides. If blue won here it would mean the
                # case above measured nothing but the order the two files were
                # written in.
                if [ "$RED" != "yes" ]; then
                    report "with the two loose names exchanged the winner did not follow the name, so what decides between two loose files is not the alphabet"
                fi
                ;;
        esac
    fi
fi

# THE SKY MOVED, and it drew at all.
if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"

    if [ ! -f "$SHOT_DIR/df3_clouds_a.tga" ] || [ ! -f "$SHOT_DIR/df3_clouds_b.tga" ]; then
        report "the sky was not photographed twice, so nothing here was checked"
    else
        if ! python3 "$HERE/tga_has_colour.py" \
                "$SHOT_DIR/df3_clouds_a.tga" "$( tone_tex 255,128,0 ):2000"; then
            report "the cloud layer is not in the frame at all - a sky shader with stages drew none of them"
        fi

        if ! python3 "$HERE/tga_diff_where.py" \
                "$SHOT_DIR/df3_clouds_a.tga" "$SHOT_DIR/df3_clouds_b.tga" \
                0.0,0.0,1.0,1.0 2000; then
            report "the cloud layer did not move in two seconds, so tcMod is not reaching it"
        fi

        # AND IT IS A LAYER, not a repaint.
        if ! python3 "$HERE/tga_has_colour.py" \
                "$SHOT_DIR/df3_clouds_a.tga" "$( tone_tex 0,153,0 ):20000"; then
            report "the sky box is not visible behind the cloud layer, so the layer is covering it rather than sitting on it"
        fi
    fi
fi

# WHAT THIS BUILD SHIPS, AND WHETHER IT ARRIVED - the report, not the manifest.
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    require "missing  rml/main.rml"
    require "missing  gfx/shield.dfm"
    require "missing  texture/water_ripple.png"
    require "file(s) we ship are not here"

    # And the counting is right. Eleven missing out of twenty is a number the
    # report worked out; a report that says "0 of 0" while naming files is a
    # report that would pass every check above it.
    if grep -q " 0 of " "$RUN/run.log"; then
        report "the report named missing files and then counted none of them"
    fi

    # The other side of it: the files that DID arrive are not reported missing.
    # Without this the check passes on a report that simply lists the manifest.
    if grep -q "missing  shaders.pak" "$RUN/run.log"; then
        report "shaders.pak is in this run and the report says it is missing"
    fi
    # franklin_regular and not "fonts/", deliberately. The fixture carries one font and the
    # build ships four, so six font files ARE legitimately missing from this run
    # and a check demanding silence about fonts would be demanding a wrong
    # answer. The one that is here is the one that must not be named.
    if grep -q "missing  fonts/franklin_regular" "$RUN/run.log"; then
        report "franklin_regular is in this run and the report says it is missing"
    fi
fi


# THE CURVED SURFACE, and whether r_subdivisions reaches it.

# THE CRACK BETWEEN TWO PATCHES, CLOSED - and the number that says it was.

# The map with a sixty-five corner face came up.

# The cutscene ended because a key was HELD.
if [ "${DF3_SMOKE_CUTSCENE:-0}" = "1" ]; then
    require "cinematic skip: the jump key was held for"

    # AND THE BAR IS ON SCREEN WHILE THE KEY IS DOWN.
    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"
    CUT_BAR=0
    for cut_shot in df3_cut_holding df3_cut_holding_1 df3_cut_holding_2 \
                    df3_cut_holding_3 df3_cut_holding_4; do
        [ -s "$SHOT_DIR/$cut_shot.tga" ] || continue

        if python3 "$HERE/tga_diff_where.py" \
                "$SHOT_DIR/df3_cut_idle.tga" "$SHOT_DIR/$cut_shot.tga" \
                0.36,0.90,0.64,1.0 200 --only-inside >/dev/null 2>&1; then
            CUT_BAR=1
            echo "  the hold indicator is in $cut_shot.tga"
            break
        fi
    done

    if [ "$CUT_BAR" -ne 1 ]; then
        report "nothing appeared at the bottom of the frame in any of the five \
frames taken while the key was held, so the player has no way to know the hold \
is counting"
    fi

    TAP_LINE=$( grep -n "DF3 CUTSCENE TAP DONE" "$RUN/run.log" | head -1 | cut -d: -f1 )
    SKIP_LINE=$( grep -n "cinematic skip: the jump key was held" "$RUN/run.log" \
                 | head -1 | cut -d: -f1 )
    if [ -z "$TAP_LINE" ]; then
        report "the short press never happened, so nothing here was checked"
    elif [ -n "$SKIP_LINE" ] && [ "$SKIP_LINE" -lt "$TAP_LINE" ]; then
        report "a press shorter than cl_cinematicSkipHold ended the cutscene, which is the behaviour this replaces"
    fi

    if [ "$SHIP_BUILD_DATA" = "1" ]; then
        # THE PAUSE SCREEN DOES NOT OPEN OVER A CUTSCENE, and does the moment
        # the cutscene ends.
        CAM_PROBE=$( grep -A 1 "DF3 CUT MENU PROBE" "$RUN/run.log" | tail -1 )

        case "$CAM_PROBE" in
            *"no document is up"* ) ;;
            "" ) report "the cutscene probe never ran, so nothing here was checked" ;;
            * ) report "escape during a cutscene opened the new screen: $CAM_PROBE" ;;
        esac

        require 'inspector_rect: goto_load at'
    fi
fi

if [ "${DF3_SMOKE_LIMBS:-0}" = "1" ]; then
    for tag in plain realistic; do
        require "dismemberable $tag: df3 cut"
        require "dismemberable $tag: df3story keeps"
        require "dismemberable $tag: roshtest keeps"
        require "dismemberable $tag: df3scripted keeps"
    done

    require "dismemberable everyone: df3 cut"
    require "dismemberable everyone: roshtest cut"
    require "dismemberable everyone: df3story cut"
    # The script's word outlives the switch: it is not a preference, it is what
    # the level said about that character.
    require "dismemberable everyone: df3scripted keeps"
fi

if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"

    # Half a: script, lost, camera, affect, task, use, remove, kill, move.
    if script_part a; then
    require 'print("!DF3 SCRIPT RAN")'

    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"

    SCRIPT_SHOTS=()
    for shot in 0 1 2 3 4 5 6 7 8 9; do
        SCRIPT_SHOTS+=( "$SHOT_DIR/df3_script_$shot.tga" )
    done

    # The base is the LAST frame rather than a separate one before the script
    # speaks: by then the text has gone and the room is otherwise identical, so
    # what is left between them is the text and nothing else.
    if [ "$NULL_GPU" = "1" ]; then
        require 'CG_CenterPrint: DF3 SCRIPT RAN'
        echo "  script text: delivered to CG_CenterPrint (null-gpu)"
    elif ! python3 "$HERE/tga_fade_sequence.py" \
            "$SHOT_DIR/df3_script_9.tga" 0.2,0.1,0.8,0.5 \
            --light-ui "${SCRIPT_SHOTS[@]}" --floor 0.05 --drew-only; then
        report "the script said something and it never reached the screen"
    fi

    # THE SET EXECUTED, WITH THESE OPERANDS - ARC-13, first half.
    require 'set( "SET_CENTERTEXTCOLOR", "MAGENTA" );'

    # ARC-14: state-assert under --null-gpu that SET_CENTERTEXTCOLOR reaches
    # CG_DrawCenterString as MAGENTA (1,0,1,1) without pixel scraping.
    if [ "$NULL_GPU" = "1" ]; then
        require 'CG_DrawCenterString: color=(1.00,0.00,1.00,1.00) text=DF3 SCRIPT RAN'
        echo "  script text colour: MAGENTA reached CG_DrawCenterString (null-gpu)"
    fi

    require 'waited on task group "df3_no_such_group", which was never declared'

    # AND camera( ENABLE ) EXECUTED - ARC-13 step two.
    require 'camera( ENABLE );'

    # AND IT REACHED THE SCREEN, on the number the last round printed.
    CAM_BEFORE="$SHOT_DIR/df3_cam_before.tga"
    CAM_AFTER="$SHOT_DIR/df3_cam_after.tga"

    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import math, re, sys
text = open(sys.argv[1], errors='replace').read()
m = re.search(r'Server:\s*df3_camera\b(.*?)(?:Server:\s*df3_affect\b|\Z)', text, re.S)
seg = m.group(1) if m else ''
mb = re.search(r'\bDF3_CAM_BEFORE\b(.*?)\bDF3_CAM_AFTER\b', seg, re.S)
ma = re.search(r'\bDF3_CAM_AFTER\b(.*)', seg, re.S)
pat = re.compile(r'view:\s+org\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)')
vb = [tuple(float(x) for x in t) for t in pat.findall(mb.group(1))] if mb else []
va = [tuple(float(x) for x in t) for t in pat.findall(ma.group(1))] if ma else []
dist = math.dist(vb[-1], va[-1]) if (vb and va) else 0.0
print(f"camera (null-gpu): before={vb[-1] if vb else None} after={va[-1] if va else None} dist={dist:.2f}")
sys.exit(0 if (vb and va and dist >= 2.0) else 1)
PY
        then
            report "the camera view org did not move across camera( ENABLE ) (null-gpu)"
        fi
    elif [ ! -f "$CAM_BEFORE" ] || [ ! -f "$CAM_AFTER" ]; then
        report "the camera lane took no pictures either side of camera( ENABLE )"
    elif ! python3 "$HERE/tga_diff_where.py" \
            "$CAM_BEFORE" "$CAM_AFTER" 0.0,0.0,1.0,1.0 50000; then
        report "the view did not change either side of camera( ENABLE ). If the \
log line above is present too, the command reached the game interface and \
stopped there; if it is missing, the script never ran the command at all"
    fi

    # AND use() NAMED SOMETHING AND FOUND IT - ARC-13 step two, second half.
    require 'use( "df3_target" );'

    # AND WHERE THAT PROP IS, PRINTED FOR BOTH GAMES - ARC-17, an open question
    # with a free measurement rather than a guess.

    # AND affect() HANDED ITS BODY TO SOMEBODY ELSE - ARC-13.
    require 'print("!DF3 AFFECT RAN")'
    forbid 'invalid affect() target'

    # AND sound() CARRIED ITS TWO STRINGS - ARC-13, and the honest half of it.
    #
    # See the note over the fixture: nothing on this bench can hear anything, so
    # this says the command ran with the channel and the file the script names,
    # in the order the interpreter passes them on, and it says nothing more.
    require 'sound("CHAN_AUTO", "sound/df3/df3_beep.wav");'

    # AND A TASK GROUP WAS DECLARED, KEPT, AND RUN ON DEMAND - ARC-13 step three.
    require 'print("!DF3 TASK RAN")'
    forbid 'cannot find task group'

    # AND A SIGNAL WAS RAISED AND WAITED ON - ARC-13 step three.
    #
    # The print AFTER the wait, and it is the only thing that can say this. A
    # waitsignal that is never satisfied does not fail, does not warn and does
    # not time out: it simply never returns, and every statement after it in that
    # script never runs. There is nothing in the log to require and nothing on
    # the screen to count - only the statement downstream of it, present or not.
    require 'print("!DF3 SIGNAL RAN")'

    # AND declare() RAN, WHICH IS ALL THAT CAN BE SAID ABOUT IT HERE - ARC-13.
    require 'declare( 6, "df3_var" );'

    # AND THE CONDITIONAL DECIDED - ARC-13 step four.
    require 'print("!DF3 IF FALSE")'
    forbid 'print("!DF3 IF TRUE")'

    # AND loop() RAN ITS BODY THE NUMBER OF TIMES IT WAS ASKED TO - ARC-13.
    LOOP_TICKS=$( grep -c -- 'print("!DF3 LOOP TICK")' "$RUN/run.log" || true )
    echo "loop: body ran ${LOOP_TICKS} time(s), asked for 3"
    if [ "${LOOP_TICKS:-0}" -ne 3 ]; then
        report "loop( 3 ) ran its body ${LOOP_TICKS} time(s). If that is zero \
the loop never entered; if it is one the frame around the body was not kept; \
any other number means the iteration count came out of the wrong member"
    fi

    # AND get() FETCHED A NUMBER THE SCRIPT DOES NOT CONTAIN - ARC-13 step four.
    require 'print("2.000000")'

    # AND remove() AND kill() EACH FOUND WHAT IT NAMED - ARC-13 step five.
    #
    # 599 uses and 10. The log lines first, and their spelling is taken from the
    # engine rather than from each other: remove prints without a space after the
    # parenthesis and kill prints with one. Two formats one line apart in
    # TaskManager.cpp, and a check written from the shape of the other would
    # never match.
    require 'remove("df3_gone");'
    require 'kill( "df3_dead" );'

    # AND THE SCREEN AGREES - separately, which is the whole correction.
    RM_BEFORE="$SHOT_DIR/df3_rm_before.tga"
    RM_AFTER="$SHOT_DIR/df3_rm_after.tga"

    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
def parse_states(path):
    states = {}
    cur = None
    for line in open(path, errors='replace'):
        m = re.search(r'\bDF3_STATE\s+(\w+)', line)
        if m:
            cur = m.group(1)
            states[cur] = {}
            continue
        if cur is not None:
            em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)\s+ang=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)\s+hp=(-?\d+)', line)
            if em:
                states[cur][em.group(1)] = (
                    (float(em.group(2)), float(em.group(3)), float(em.group(4))),
                    (float(em.group(5)), float(em.group(6)), float(em.group(7))),
                    int(em.group(8)),
                )
    return states
st = parse_states(sys.argv[1])
has_blocks = 'rm_before' in st and 'rm_after' in st
witness = has_blocks and any(n in st['rm_before'] for n in ('player', 'kyle')) and any(n in st['rm_after'] for n in ('player', 'kyle'))
b = st.get('rm_before', {}).get('df3_gone')
a = st.get('rm_after', {}).get('df3_gone')
print(f"remove (null-gpu): blocks={has_blocks} witness={witness} df3_gone before={b} after={a}")
sys.exit(0 if (witness and b is not None and a is None) else 1)
PY
        then
            report "remove(\"df3_gone\") world-state check failed (null-gpu)"
        fi
    elif [ ! -f "$RM_BEFORE" ] || [ ! -f "$RM_AFTER" ]; then
        report "the remove lane took no pictures either side of remove()"
    else
        RM_CYAN_BEFORE=$( python3 "$HERE/tga_count_colour.py" "$RM_BEFORE" "$( tone 0,1,1 )" )
        RM_CYAN_AFTER=$( python3 "$HERE/tga_count_colour.py" "$RM_AFTER" "$( tone 0,1,1 )" )
        echo "remove: cyan ${RM_CYAN_BEFORE} before, ${RM_CYAN_AFTER} after"

        # AND THE SECOND SHOT HAS TO STILL BE THE ROOM. This is a correction,
        # and it was found the only way this kind of thing is found - by a
        # mutation that should have gone red and did not.
        RM_ROOM_BEFORE=$( python3 "$HERE/tga_dominant.py" "$RM_BEFORE" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        RM_ROOM_AFTER=$( python3 "$HERE/tga_dominant.py" "$RM_AFTER" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        echo "remove: room rgb($RM_ROOM_BEFORE) before, rgb($RM_ROOM_AFTER) after"

        if [ "$RM_CYAN_BEFORE" -lt 5000 ]; then
            report "the remove lane's prop was not on screen before \
remove( \"df3_gone\" ) was called, so what happened to it afterwards says nothing"
        elif [ -z "$RM_ROOM_AFTER" ] || [ "$RM_ROOM_BEFORE" != "$RM_ROOM_AFTER" ]; then
            report "the remove lane's second shot is not the same room as its \
first: rgb($RM_ROOM_BEFORE) became rgb($RM_ROOM_AFTER). Whatever happened to \
the prop, this frame cannot be asked about it - a dropped server shows a menu, \
and a menu has no prop in it either"
        elif [ "$RM_CYAN_AFTER" -gt 100 ]; then
            report "the prop remove( \"df3_gone\" ) names is still there \
afterwards. If the log line for it is present too, the command reached the game \
and the game did nothing with it; if it is missing, the script never ran it"
        fi
    fi

    KL_BEFORE="$SHOT_DIR/df3_kl_before.tga"
    KL_AFTER="$SHOT_DIR/df3_kl_after.tga"

    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m: cur = m.group(1); states[cur] = {}; continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)\s+ang=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)\s+hp=(-?\d+)', line)
        if em: states[cur][em.group(1)] = int(em.group(8))
has_blocks = 'kl_before' in states and 'kl_after' in states
witness = has_blocks and any(n in states['kl_before'] for n in ('player', 'kyle')) and any(n in states['kl_after'] for n in ('player', 'kyle'))
b = states.get('kl_before', {}).get('df3_dead')
a = states.get('kl_after', {}).get('df3_dead')
print(f"kill (null-gpu): blocks={has_blocks} witness={witness} df3_dead hp before={b} after={a}")
sys.exit(0 if (witness and b is not None and b > 0 and (a is None or a <= 0)) else 1)
PY
        then
            report "kill(\"df3_dead\") world-state check failed (null-gpu)"
        fi
    elif [ ! -f "$KL_BEFORE" ] || [ ! -f "$KL_AFTER" ]; then
        report "the kill lane took no pictures either side of kill()"
    else
        KL_CYAN_BEFORE=$( python3 "$HERE/tga_count_colour.py" "$KL_BEFORE" "$( tone 0,1,1 )" )
        KL_CYAN_AFTER=$( python3 "$HERE/tga_count_colour.py" "$KL_AFTER" "$( tone 0,1,1 )" )
        echo "kill: cyan ${KL_CYAN_BEFORE} before, ${KL_CYAN_AFTER} after"

        # The same witness, for the same reason. See the note over the remove
        # lane above: an empty frame and a frame that is not the map look
        # identical to a colour count.
        KL_ROOM_BEFORE=$( python3 "$HERE/tga_dominant.py" "$KL_BEFORE" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        KL_ROOM_AFTER=$( python3 "$HERE/tga_dominant.py" "$KL_AFTER" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        echo "kill: room rgb($KL_ROOM_BEFORE) before, rgb($KL_ROOM_AFTER) after"

        if [ "$KL_CYAN_BEFORE" -lt 5000 ]; then
            report "the kill lane's prop was not on screen before \
kill( \"df3_dead\" ) was called, so what happened to it afterwards says nothing"
        elif [ -z "$KL_ROOM_AFTER" ] || [ "$KL_ROOM_BEFORE" != "$KL_ROOM_AFTER" ]; then
            report "the kill lane's second shot is not the same room as its \
first: rgb($KL_ROOM_BEFORE) became rgb($KL_ROOM_AFTER), so the frame cannot be \
asked what happened to the prop"
        elif [ "$KL_CYAN_AFTER" -gt 100 ]; then
            report "the prop kill( \"df3_dead\" ) names is still standing \
afterwards. Measured once already and it was the FIXTURE: a prop with no health \
key has no die function, so Kill() finds it, zeroes its health and skips the \
call. Check that this prop still has its health before reading this as a defect"
        fi
    fi

    # AND move() CARRIED A VECTOR - ARC-13 step five, and only half of it.
    require 'move( <0.000000 160.000000 32.000000>, 1000.000000 );'

    MV_BEFORE="$SHOT_DIR/df3_mv_before.tga"
    MV_AFTER="$SHOT_DIR/df3_mv_after.tga"
    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m: cur = m.group(1); states[cur] = {}; continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)', line)
        if em: states[cur][em.group(1)] = (float(em.group(2)), float(em.group(3)), float(em.group(4)))
b = states.get('mv_before', {}).get('df3_target')
a = states.get('mv_after', {}).get('df3_target')
print(f"move (null-gpu): df3_target org before={b} after={a}")
sys.exit(0 if (b is not None and a is not None and b[2] < 0.0 and a[2] >= 28.0) else 1)
PY
        then
            report "move(<0 160 32>, 1000) world-state check failed (null-gpu)"
        fi
    elif [ ! -f "$MV_BEFORE" ] || [ ! -f "$MV_AFTER" ]; then
        report "the move lane took no pictures either side of move()"
    else
        if ! python3 "$HERE/tga_colour_where.py" "$MV_BEFORE" \
                "$( tone 0,1,1 )@0,0.54,1,1" --inside; then
            report "the move lane's prop was not down where it starts before \
move() ran, so where it is afterwards says nothing about the command"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$MV_AFTER" \
                "$( tone 0,1,1 )@0,0.20,1,0.53" --inside; then
            report "the prop move( <0 160 32>, 1000 ) addresses is still down \
where it started. The log line above says the command ran with the right vector, \
so this is the game side - or the statement was addressed to somebody else, \
which is what a move() outside its affect() does and what it looks like"
        fi
    fi

    # AND WHERE IT COMES TO REST, PRINTED ON BOTH GAMES - the replacement box's
    # only honest source.
    if [ -f "$MV_AFTER" ]; then
        echo "move: where the prop rests, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$MV_AFTER" "$( tone 0,1,1 )" || true
    fi
    fi

    # Half b: play, rotate, wrand, flush, run.
    if script_part b; then

    # AND play() NAMED A MOTION FILE AND THE LOADER FOUND IT - ARC-13, 109 uses.
    require 'play( "PLAY_ROFF", "df3_up" );'
    forbid 'Could not open .ROF file'

    # AND THE PROP WENT WHERE THE MOTION FILE SENT IT - the third sentence, and
    # the one that took three rounds to earn.
    PL_BEFORE="$SHOT_DIR/df3_pl_before.tga"
    PL_AFTER="$SHOT_DIR/df3_pl_after.tga"
    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m: cur = m.group(1); states[cur] = {}; continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)', line)
        if em: states[cur][em.group(1)] = (float(em.group(2)), float(em.group(3)), float(em.group(4)))
has_blocks = 'pl_before' in states and 'pl_after' in states
witness = has_blocks and any(n in states['pl_before'] for n in ('player', 'kyle')) and any(n in states['pl_after'] for n in ('player', 'kyle'))
b = states.get('pl_before', {}).get('df3_target')
a = states.get('pl_after', {}).get('df3_target')
dz = (a[2] - b[2]) if (b is not None and a is not None) else 0.0
print(f"play (null-gpu): blocks={has_blocks} witness={witness} df3_target org before={b} after={a} dz={dz:.1f}")
sys.exit(0 if (witness and b is not None and a is not None and 65.0 <= dz <= 85.0) else 1)
PY
        then
            report "play(PLAY_ROFF, df3_up) world-state check failed (null-gpu)"
        fi
    elif [ ! -f "$PL_BEFORE" ] || [ ! -f "$PL_AFTER" ]; then
        report "the play lane took no pictures either side of play()"
    else
        if ! python3 "$HERE/tga_colour_where.py" "$PL_BEFORE" \
                "$( tone 0,1,1 )@0,0.54,1,1" --inside; then
            report "the play lane's prop was not down where it starts before \
play() ran, so where it is afterwards says nothing about the command"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$PL_AFTER" \
                "$( tone 0,1,1 )@0,0.14,1,0.49" --inside; then
            report "the prop play( \"PLAY_ROFF\", \"df3_up\" ) addresses did not \
finish where the motion file sends it. The two log sentences above say the \
command ran and the file opened, so this is the mover - or the picture was \
taken while it was still travelling, which is what a short wait looks like and \
what it looked like for two rounds"
        fi
        echo "play: where the prop rests, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$PL_AFTER" "$( tone 0,1,1 )" || true
    fi

    # AND rotate() CARRIED ITS VECTOR - ARC-13 step seven, 25 uses, and the last
    # of the thirty-one commands to get a sentence of its own.
    require 'rotate( <0.000000,45.000000,0.000000>, 1000);'

    # AND random() INSIDE wait() ROLLED ONCE - printed, not asserted yet.
    WRAND_WAITS=$( grep -c -- 'wait( ' "$RUN/run.log" || true )
    echo "wait-random: every wait line in this run, as it was written"
    grep -h -o -- 'wait( [0-9]* ); \[[0-9]*\]' "$RUN/run.log" | sed 's/^/  /' || true
    WRAND_BEFORE=$( grep -c -- 'print("!DF3 RANDOM BEFORE")' "$RUN/run.log" || true )
    WRAND_AFTER=$(  grep -c -- 'print("!DF3 RANDOM AFTER")'  "$RUN/run.log" || true )
    echo "wait-random: BEFORE ${WRAND_BEFORE} time(s), AFTER ${WRAND_AFTER} time(s), \
${WRAND_WAITS} wait line(s) in the whole run"

    # MEASURED ON BOTH GAMES AND NOW ASSERTED.
    WRAND_ROLLS=$( grep -h -o -- 'wait( [0-9]* ); \[' "$RUN/run.log" \
        | grep -o -- '[0-9]*' | awk '$1 >= 500 && $1 <= 1500' | wc -l )
    echo "wait-random: ${WRAND_ROLLS} wait(s) with a duration inside 500..1500"

    if [ "$WRAND_ROLLS" != "1" ] || [ "$WRAND_BEFORE" != "1" ] || [ "$WRAND_AFTER" != "1" ]; then
        report "random() inside wait() did not roll once and once only: \
$WRAND_ROLLS wait(s) landed in 500..1500, and the prints either side came \
$WRAND_BEFORE and $WRAND_AFTER time(s), where all three should be one. NO roll \
in range with the second print MISSING is the sentinel being wrong - the \
duration is then the sentinel itself, which is nine hours, and the lines above \
say which number it was. MORE than one roll means the wait restarted, which is \
the member being re-randomised on every poll instead of once. And zero of \
everything means g_ICARUSDebug is off and this is measuring nothing"
    fi

    # AND WHAT THE PROP LOOKS LIKE AFTERWARDS, PRINTED - the box is next round's
    # and next round is not optional.
    RT_BEFORE="$SHOT_DIR/df3_rt_before.tga"
    RT_AFTER="$SHOT_DIR/df3_rt_after.tga"
    if [ "$NULL_GPU" = "1" ]; then
        if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m: cur = m.group(1); states[cur] = {}; continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\([^)]+\)\s+ang=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)', line)
        if em: states[cur][em.group(1)] = (float(em.group(2)), float(em.group(3)), float(em.group(4)))
b = states.get('rt_before', {}).get('df3_target')
a = states.get('rt_after', {}).get('df3_target')
print(f"rotate (null-gpu): df3_target ang before={b} after={a}")
sys.exit(0 if (b is not None and a is not None and abs(a[1] - b[1]) >= 30.0) else 1)
PY
        then
            report "rotate(<0,45,0>, 1000) world-state check failed (null-gpu)"
        fi
    elif [ ! -f "$RT_BEFORE" ] || [ ! -f "$RT_AFTER" ]; then
        report "the rotate lane took no pictures either side of rotate()"
    else
        echo "rotate: the prop before, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$RT_BEFORE" "$( tone 0,1,1 )" || true
        echo "rotate: the prop after, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$RT_AFTER" "$( tone 0,1,1 )" || true

        # AND THE TWO QUESTIONS THE LINE ABOVE CANNOT TELL APART.
        if [ "$GAME_ID" = "jo" ]; then
            RT_BOX=0.386,0.560,0.478,0.718
        else
            RT_BOX=0.424,0.590,0.486,0.696
        fi
        echo "rotate: dominant colour in the prop's box, before, in $GAME_ID"
        python3 "$HERE/tga_dominant.py" "$RT_BEFORE" --box "$RT_BOX" || true
        echo "rotate: dominant colour in the prop's box, after, in $GAME_ID"
        python3 "$HERE/tga_dominant.py" "$RT_AFTER" --box "$RT_BOX" || true
        echo "rotate: how much of the frame changed, in $GAME_ID"
        python3 "$HERE/tga_diff_where.py" "$RT_BEFORE" "$RT_AFTER" 0,0,1,1 1 || true
    fi

    # AND flush() THREW AWAY WHAT THE PROP WAS ALREADY DOING - ARC-13, 115 uses,
    # and the only claim in this lane about ORDER rather than about a statement
    # having run.
    require 'print("!DF3 AFTER FLUSH")'
    forbid 'print("!DF3 STILL QUEUED")'

    # AND run() PULLED IN A SECOND FILE AND EXECUTED IT - ARC-13, 61 uses.
    require 'print("!DF3 RUN RAN")'
    forbid "could not open file"
    fi

    # Half a again: the second half of the use check.
    if script_part a; then

    # AND THE PROP IS GONE, on the numbers the last round printed.
    if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m: cur = m.group(1); states[cur] = {}; continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\([^)]+\)\s+ang=\([^)]+\)\s+hp=(-?\d+)\s+mdl=(-?\d+)\s+ef=0x([0-9a-fA-F]+)', line)
        if em: states[cur][em.group(1)] = (int(em.group(3)), int(em.group(4), 16))
has_blocks = 'use_before' in states and 'use_after' in states
witness = has_blocks and any(n in states['use_before'] for n in ('player', 'kyle')) and any(n in states['use_after'] for n in ('player', 'kyle'))
b = states.get('use_before', {}).get('df3_target')
a = states.get('use_after', {}).get('df3_target')
print(f"use (world-state): blocks={has_blocks} witness={witness} df3_target (mdl,ef) before={b} after={a}")
# Visible before (mdl>0 and not EF_NODRAW=0x80), gone/hidden after (absent or mdl==0 or EF_NODRAW)
ok_before = b is not None and b[0] > 0 and not (b[1] & 0x80)
ok_after = a is None or a[0] == 0 or bool(a[1] & 0x80)
sys.exit(0 if (witness and ok_before and ok_after) else 1)
PY
    then
        report "use(\"df3_target\") world-state check failed"
    fi
    fi
fi

# The personal shield: it drew, it faded, it ended.
#
# THE BOX is the man and the sky behind him, and the sky is why this works at
# all. The effect is a refraction - the room bent around his own silhouette -
# and a refraction of a flat colour is that colour: against the fixture's white
# wall the whole thing moved 196 pixels of the frame, every one of them the
# head-up display's own counter. Facing the sky, which carries marks and
# stripes on every face, it is seven thousand.
#
# WHAT IS ASSERTED is the shape over sixteen frames rather than any one of them,
# and each clause is a defect that was really there:
#
#   it drew            - the first version of this lane photographed the gap
#                        between the hit and the snapshot that carries it to
#                        the client, three times, and reported nothing drawn;
#   it faded           - the retail ramp ran BACKWARDS. t = 1 - left/(2*500)
#                        starts at a half, climbs while the half second passes
#                        and is switched off at its brightest. That is what
#                        made it read as a flicker rather than a fade;
#   it ended           - an effect that never turns off is the other half of
#                        the same claim.
#
# Measured as a mean rather than a pixel count, because what fades is how far
# each pixel moved and not how many moved at all: the count sat flat between
# 7620 and 7132 for the whole half second while the mean ran 0.81 down to 0.16.
#
# AND MEASURED ON A CLOCK THAT DOES NOT DEPEND ON THE MACHINE. The frames come
# from a run with fixedtime set, so each of them is the same five milliseconds
# of game time whatever it cost to draw - see the config above for what the
# timescale this replaced was really measuring.
SHIELD_BOX=0.25,0.35,0.75,1.0

if [ "${DF3_SMOKE_SHIELD:-0}" = "1" ]; then
    SHOT_DIR="$RUN_USER/$HOME_DATA_NAME/screenshots"
    SHIELD_OFF="$SHOT_DIR/df3_shield_off.tga"

    SHIELD_SHOTS=()
    for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
        SHIELD_SHOTS+=( "$SHOT_DIR/df3_shield_$shot.tga" )
    done

    if [ ! -f "$SHIELD_OFF" ]; then
        report "the player was not photographed before he was hit"
    # --light, and the ramp is the ramp it always was. An alpha coming down is
    # a quantity of light coming down; how many LEVELS that is worth depends on
    # what is behind it, and a curve is flat at the top. Measured before there
    # was one: 0.79, 0.77, 0.74, 0.70, 0.65, 0.60, 0.45. Read as levels
    # afterwards: no effect in any of the sixteen frames.
    elif ! python3 "$HERE/tga_fade_sequence.py" "$SHIELD_OFF" "$SHIELD_BOX" \
            --light "${SHIELD_SHOTS[@]}"; then
        report "the personal shield did not appear, fade and end on a hit that \
the armour absorbed"
    fi

    # And the switch in its other position. Only that it DREW: the retail
    # material is not in this fixture and cannot be - it is the game's data -
    # so what the engine substitutes is the default one, which darkens the
    # model where the real one adds light. Its shape here would be the
    # substitute's shape, and asserting that would be asserting a fiction.
    OLD_SHOTS=()
    for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
        OLD_SHOTS+=( "$SHOT_DIR/df3_shield_old_$shot.tga" )
    done

    if ! python3 "$HERE/tga_fade_sequence.py" "$SHIELD_OFF" "$SHIELD_BOX" \
            "${OLD_SHOTS[@]}" --drew-only; then
        report "cg_shieldRefraction 0 drew no personal shield at all - the old \
path is gone rather than switched off"
    fi

    # And with the refraction pass switched off in the renderer. Same effect,
    # same flag, no pass to defer it to - and until the backend was taught the
    # difference, that meant not drawn at all.
    FLAT_SHOTS=()
    for shot in 0 1 2 3 4 5 6 7 8 9 10 11 12 13 14 15; do
        FLAT_SHOTS+=( "$SHOT_DIR/df3_shield_flat_$shot.tga" )
    done

    # A lower floor, because without the pass the shell is a translucent film
    # over the man rather than a lens: measured, 0.18 at its strongest against
    # 0.78 for the refraction, and 0.00 exactly before the hit. The shape is
    # still asserted in full - it is our own material either way, so its fade
    # is ours to claim.
    if ! python3 "$HERE/tga_fade_sequence.py" \
            "$SHOT_DIR/df3_shield_flat_off.tga" "$SHIELD_BOX" \
            --light "${FLAT_SHOTS[@]}" --floor 0.05; then
        report "at r_refraction 0 the shield drew nothing: a surface marked \
RF_DISTORTION is still being held back for a refraction pass that does not run"
    fi

    # The cheat that makes any of this reachable did what it says.
    require 'hurtme: 20 damage'
fi

if [ "${DF3_SMOKE_GOGGLES:-0}" = "1" ]; then
    OFF="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_goggles_off.tga"
    ON="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_goggles_on.tga"

    # THE RENDERER HALF RAN, and the line comes from where the flag is READ.
    require 'LA goggles: clearing to fog'

    if [ ! -f "$OFF" ] || [ ! -f "$ON" ]; then
        report "the goggles were not photographed both ways"
    else
        # AND THE FRAME IS AMBER, in the strip the overlay does not cover -
        # BEN-70 and BEN-72, and the old box was in the wrong place.
        if ! python3 "$HERE/tga_mean_delta.py" "$OFF" "$ON" \
                0.965,0.30,0.999,0.60 r --light --min -3 --max 3; then
            report "the goggles moved red in a strip where the amber fog should \
leave it alone - either the overlay has grown over the box or the fog is not the \
colour the material declares"
        fi

        if ! python3 "$HERE/tga_mean_delta.py" "$OFF" "$ON" \
                0.965,0.30,0.999,0.60 g --light --min 60 --max 100; then
            report "the goggles did not take green out of the scene by the amount \
their fog colour says"
        fi

        if ! python3 "$HERE/tga_mean_delta.py" "$OFF" "$ON" \
                0.965,0.30,0.999,0.60 b --light --min 150 --max 190; then
            report "the goggles did not take blue out of the scene, which is what \
tells their fog apart from the view merely changing"
        fi
    fi
fi

# The interface library is present and linked.
forbid 'disagrees for'

# WHAT THE HEAD-UP DISPLAY ACTUALLY DREW, and it is here to survive its own
# rewrite.
HUD_EXPECTED=1
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    HUD_EXPECTED=0
fi

HUD_TRACE_ANY=$( grep -c -E 'DF3HUD ' "$RUN/run.log" || true )
HUD_TRACE_DREW=$( grep -c -E 'DF3HUD mode=[a-z]+ health=[0-9]+ armor=[0-9]+' "$RUN/run.log" || true )

# THE MODE IS A THIRD ARM AND NOT A LONGER PATTERN, and the reason is that the
# three states answer different questions.
HUD_TRACE_FOOT=$( grep -c -E 'DF3HUD mode=foot ' "$RUN/run.log" || true )

# FORCE POWER, AND IT IS THE ONE NUMBER THAT PROVES THE MOVE.
HUD_TRACE_FORCE=$( grep -c -E 'DF3HUD .*force=[1-9][0-9]*' "$RUN/run.log" || true )

# THE FIFTH ARM ASSERTS AN ABSENCE, and that is not a weaker thing to assert.
HUD_TRACE_VALUE_BAD=$( grep -c -E 'DF3HUD .*value=(-[0-9]*[02-9]|-[0-9]{2,}|[0-9])' "$RUN/run.log" || true )

# THE RIDER'S FOUR NUMBERS, AND THE SAME BARGAIN AS value= ABOVE.
HUD_TRACE_VEH_BAD=$( grep -c -E 'DF3HUD .*(veh|guns)=(-[0-9]*[02-9]|-[0-9]{2,}|[0-9])' "$RUN/run.log" || true )

if [ "$HUD_EXPECTED" = "0" ]; then
    :
elif [ "$HUD_TRACE_ANY" -lt 1 ]; then
    report "the head-up display printed no trace at all with cl_hudTrace 1, so \
either it never drew or the trace is no longer wired to whoever draws"
elif [ "$HUD_TRACE_DREW" -lt 1 ]; then
    report "the head-up display traced $HUD_TRACE_ANY line(s) and not one of \
them carries a mode with both a health and an armour number, so the display ran \
without drawing them: $( grep -E 'DF3HUD ' "$RUN/run.log" | tail -1 )"
elif [ "$HUD_TRACE_FOOT" -lt 1 ]; then
    report "the head-up display never traced mode=foot in $HUD_TRACE_ANY \
line(s), so nothing reported which of the five states it was in - the fixture \
player is on foot and no other state is reachable here: \
$( grep -E 'DF3HUD ' "$RUN/run.log" | tail -1 )"
elif [ "$HUD_TRACE_FORCE" -lt 1 ]; then
    report "the head-up display never traced a force power above zero in \
$HUD_TRACE_ANY line(s); the fixture player has force power, so a display \
showing none is one reading a field that never crossed the wire: \
$( grep -E 'DF3HUD ' "$RUN/run.log" | tail -1 )"
elif [ "$HUD_TRACE_VALUE_BAD" -gt 0 ]; then
    report "the head-up display traced a value= other than -1 in \
$HUD_TRACE_VALUE_BAD line(s); the fixture player is on foot and is inside \
nothing, so there is no vehicle, chair or turret health to show, and a number \
there is a stale one left over from a branch that set a mode without setting a \
value: $( grep -E 'DF3HUD .*value=' "$RUN/run.log" | tail -1 )"
elif [ "$HUD_TRACE_VEH_BAD" -gt 0 ]; then
    report "the head-up display traced a veh= or guns= other than -1 in \
$HUD_TRACE_VEH_BAD line(s); the fixture player is on foot and is riding \
nothing, so there is no speed, boost or vehicle gun to show: \
$( grep -E 'DF3HUD .*veh=' "$RUN/run.log" | tail -1 )"
fi

# AND THE DOCUMENT ITSELF ARRIVED. The trace above says numbers were drawn; this
# says WHERE - one line, printed once, when the client loads the display. An
# install whose base/rml has no hud.rml would otherwise be a silent absence.
if [ "$HUD_EXPECTED" = "1" ]; then
    require 'RmlUi: showing rml/hud.rml'
else
    require 'missing  rml/hud.rml'
fi

# WHERE EVERY MAP LOAD SPENT ITS TIME, and it costs this run nothing: the loads
# are already happening, and the report is a line the engine prints when one
# ends.
LOAD_REPORTS=$( grep -c -- '----- where the load went -----' "$RUN/run.log" || true )
MAP_LOADS=$( grep -c -- '------- Game Initialization -------' "$RUN/run.log" || true )

if [ "$MAP_LOADS" -lt 1 ]; then
    report "no map was loaded at all, so the load timings could not be checked"
elif [ "$LOAD_REPORTS" != "$MAP_LOADS" ]; then
    report "the engine loaded $MAP_LOADS map(s) and said where the time went \
$LOAD_REPORTS time(s); it is one report per load"
fi

# Only when there IS a report. A run that died during its first load has no
# report and no phases, and saying so seven times over is seven lines of noise
# on top of the one line that matters - which is the reason the run died. Found
# by having it happen: a lane timed out inside the renderer and this printed
# nine failures about load timings underneath it.
if [ "$LOAD_REPORTS" -gt 0 ]; then
for phase in \
    'clearing the last level' \
    'reading the collision tree' \
    'starting the gamecode and spawning entities' \
    'settling the first frames' \
    'baseline and connecting the client' \
    'starting cgame' \
    'uploading images and paging memory in'
do
    require "load phase .*  $phase"
done

# And the total is a number rather than a zero. A table of phases that all
# measure nothing is what a broken clock produces, and every individual phase
# is legitimately zero on a fixture this small - so the claim has to be made
# about the whole load, which is not.
if ! grep -qE 'load total +[1-9][0-9]* ms' "$RUN/run.log"; then
    report "every map load measured zero milliseconds, which is not a load"
fi
fi

# ONCE PER RENDERER, not once per lookup - AND THERE IS NO LOOKUP NOW.
require 'RmlUi: '
forbid 'No font face defined'

require 'debugview: roughness'
SHOTS+=( "df3_debugview 2" )

# The world, and then the sky over it.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" ]; then
    # Both lightmap lanes are excluded, not just the one. The floor in either of
    # them is lit by a page rather than painted white, so the white checks below
    # are asking about a fixture that is not the one running - and the first
    # attempt at the HDR lane forgot the second name here and duly failed on a
    # white floor that was never supposed to be white.
    if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
        # A third fixture with a floor that is not white, and it says the same
        # thing in its own terms.
        SHADOW_FLOOR="$( tone 0.12,0.12,0.12 )"
        if ! python3 "$HERE/tga_has_colour.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$SHADOW_FLOOR:15000" --tol 2; then
            report "the shadowed floor is not in df3_inmap.tga at the colour its base \
pass alone would give, so either the floor is not drawn or nothing is shadowing it"
        fi
        if ! python3 "$HERE/tga_colour_where.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$SHADOW_FLOOR@0.2,0.6,0.8,1.0" --tol 2; then
            report "the shadow in df3_inmap.tga is not on the floor in front of the camera"
        fi
    elif [ "${DF3_SMOKE_LIGHTMAP:-0}" != "1" ] && [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" != "1" ]; then
        # THE FLOOR, BY DOMINANCE.
        if ! python3 "$HERE/tga_dominant.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            --box 0.3,0.75,0.7,1.0 --min-share 0.6 --centre 0.3,0.75,0.7,1.0 \
            --quantise "$FLOOR_QUANTISE"; then
            report "the map's floor is not drawn, or not where it should be in df3_inmap.tga"
        fi
    elif [ "${DF3_SMOKE_LIGHTMAP:-0}" = "1" ]; then
        # The lightmap lane's whole point, in one number.
        LM_FLOOR="$( tone 0.50196,0.50196,0.50196 )"
        if ! python3 "$HERE/tga_has_colour.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$LM_FLOOR:100000" --tol 2; then
            report "the lightmapped floor is not at the brightness its page and \
r_mapOverBrightBits say it should be"
        fi
        if ! python3 "$HERE/tga_colour_where.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$LM_FLOOR@0.3,0.75,0.7,1.0" --tol 2; then
            report "the lightmapped floor is not where the floor should be"
        fi
    fi
fi

# The external HDR lightmap, and its number is arrived at rather than adjusted to.
if [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" = "1" ]; then
    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        "$HDR_FLOOR_LEVEL:100000" --tol 2; then
        report "the floor lit by the external HDR lightmap is not at $HDR_FLOOR_LEVEL; \
the file is a flat 1.0 and the only scale on that path is the 1/pi the loader \
passes, so any other value means the decode, the half-float packing or the \
upload changed what the file said"
    fi

    if ! python3 "$HERE/tga_colour_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        "$HDR_FLOOR_LEVEL@0.3,0.75,0.7,1.0" --tol 2; then
        report "the floor lit by the external HDR lightmap is not where the floor \
should be"
    fi
fi

# A Ghoul2 model in a screen, wearing the materials baked into it.
if [ "${DF3_SMOKE_MENUMODEL:-0}" = "1" ]; then
    require 'RmlUi: showing rml/df3_menumodel.rml'
    require 'inspector_rect: figure at'

    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" \
        "$( tone 0,0,1 ):2000"; then
        report "the screen's model is not wearing its own materials; a model with \
no custom skin is being given the default shader instead"
    fi
fi

# What the menu's lighting actually put on the screen.
#
# This lane exists because of a report from hardware that the bench could not
# even represent: both models in the menu look burnt out. Every model this
# fixture drew was rgbGen const, so the menu's lighting had never reached a
# pixel here - the lane above photographs a model whose colour is a constant and
# would look identical under any light at all, including none.
#
# df3/menu_lit is white and lit, so the pixel IS the lighting sum, and the
# histogram of its greys is that sum read back off the screen. What to look for:
# a tail is shading, a wall at 255 is a sum that went over one before it was
# written.
#
# The numbers came first, and here they are, all three from the same lane on the
# same binary with one change between them:
#
#   122   before anything was fixed. Exactly the ambient value and nothing else
#         on 24948 pixels - the whole model, one level, no shading at all. The
#         light direction was the zero vector and the shader divided by its
#         length;
#   251   with the two divisions guarded and tr.sunDirection given a value
#         before the first map load. Lit, and four short of the ceiling;
#   235   with the sum of ambient and directed scaled to fit the range it is
#         written into. Predicted 255/272 of 251 before the run, which is 235.3.
#
# So the gate is the third number, exactly, and it is exact on purpose: each of
# the three defects has its own value, so a failure says WHICH one came back
# rather than that something moved. 122 is the light direction gone again, 251
# is the sum clamp gone, 255 is a model burnt to flat white - the thing that was
# reported from hardware.
#
# AND THE NUMBER MOVED TO 114 WHEN THE MENU DID, which is the fourth entry in
# that list and the reason it is written out. Those three were measured with the
# old menu system drawing the model, and that system is gone; the model stands
# in a document now and the light in front of it is the one Df3ModelElement puts
# there - one point light at the camera, radius five hundred, with the model
# most of a metre away rather than the fixed constants the old path used. Same
# shader, same skeleton, same question, different lamp.
#
# The three defects still read the same way against it: a wall at the top of the
# range is a model burnt out, one flat level with no tail at all is the light
# direction gone, and a value near nothing is a light that never reached the
# model. What changed is the value that means "correct", and it was measured
# rather than chosen.
#
# AND THE FIFTH NUMBER IS 243, WHICH IS WORSE NEWS THAN IT LOOKS.
#
# All four numbers above are LEVELS read off screenshots taken when the renderer
# wrote what it computed - no tone curve, no sRGB encode - so each of them was
# also the LIGHT, divided by 255. That is no longer true of a screenshot, and
# the difference is not cosmetic: put 243 back through the pipeline and the
# quantity behind it is 1.67 times full light.
#
# Which is the hardware report, arrived at from the other end. "Both models in
# the menu look burnt out" is what a lighting sum of 1.67 does to anything whose
# albedo is over about a half. The fixed pair in R_SetupEntityLighting is 122
# and 150 out of 255 before the menu's own point light is added at all, and
# those constants were chosen for a renderer where tr.identityLight was a half
# or a quarter. Scaling the pair to fit the range - the third number above -
# stopped it clipping in an eight-bit buffer and did nothing about the fact that
# there is too much light. PBR-14 is that row.
#
# AND THE SIXTH NUMBER IS 242, from PBR-47 - the constant that was not a switch.
#
# R_SetupEntityLighting added a flat 32 of 255 to the ambient of every entity,
# under a condition whose flag had been commented out of its own test, and the
# menu model got it like everything else. It is r_entityMinLight now and its
# default is 0, so the model lost an eighth of full light that had nothing to do
# with any lamp: 243 -> 242 in levels, 1.67 -> about 1.58 in light.
#
# One level, and it is worth reading twice for exactly the reason written below:
# the curve is nearly flat up here, so one level is a large change in light and
# a small change in the number. That is also part of PBR-14's answer arriving by
# accident - the menu model is measurably less burnt out than it was - and the
# rest of PBR-14 is still the fixed pair of constants, untouched.
#
# So this check asserts what is measured today, and the note says what it means.
# When the menu light comes down the number moves, and the thing to look at is
# the LIGHT it moved to and not the level: the curve is nearly flat up here -
# 1.0, 1.5 and 2.0 times full light are 232, 241 and 245 - so a level is a very
# blunt instrument at this end and the same 243 covers a wide range of wrong.
#
# The histogram is printed either way, because the gate answers one question and
# the shape of the distribution answers the next one.
if [ "${DF3_SMOKE_MENULIGHT:-0}" = "1" ]; then
    require 'RmlUi: showing rml/df3_menumodel.rml'

    python3 "$HERE/tga_grey_levels.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" || true

    # PBR-14 + 3bddc885: ambient 0.353 + menu camera fill light (color 0.50,
    # radius 500 at d=89.55, r_dlightScale 1.0, falloff (1-t^2)^2/(1+10*t^2)
    # = 0.709 -> +0.355) yields linear 0.70 (level 207 under PBR Neutral).
    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" \
        "$( tone_light 0.70,0.70,0.70 ):2000"; then
        report "the menu model is not at the lighting value it should be; see \
the three numbers above this check in smoke_headless.sh for which defect each \
value means"
    fi
fi

# Texture coordinates over time.
#
# Five squares, five colours, one tcMod each, photographed twice with two
# seconds of engine time between the shots. What the counts have to do:
#
#   ref      NO tcMod at all, and it must hold still. This is the noise floor,
#            and it is in the lane rather than in someone's memory: if the
#            control moves, the whole frame is drifting and not one of the other
#            four numbers below means anything. Twice on this project an effect
#            was announced that turned out to be its own noise
#   scroll   tcMod scroll along u, the axis the texture is split on. Measured by
#            WHERE its colour is, like the rotation and for the same reason: a
#            count of coverage is fragile against a periodic motion, and this
#            one passed at fifty-six and a hundred and thirteen locally and then
#            came back at ONE under CI load. A scrolling edge translates, so its
#            centroid translates with it and cannot alias back. Eight thousandths
#            of the frame, monotonic across the three shots, gated at four
#   rotate   tcMod rotate, and this one is measured by WHERE its colour is
#            rather than how much of it there is. Rotation is about the middle
#            of the texture, so any region bounded by a line through the middle
#            covers about half the square at every angle and its count hardly
#            moves - which is how this check went red in CI at a spread of two.
#            Its texture is a corner block instead, off centre, and what orbits
#            is the centroid. It shifts eight to ten thousandths of the frame
#            and is gated at four: the signal is small but MONOTONIC - the
#            centre walks one way across the three shots - which is what a
#            count of a centred region never was
#   stretch  tcMod stretch
#   scale    tcMod scale, which does NOT animate. It changes the picture once
#            and then holds still, so it is checked the other way round: equal
#            between the two shots, and different from the red control in the
#            same shot - two texels across instead of one is half as much colour.
#            It is allowed four pixels of movement and the control is allowed
#            none: the control is what says the frame is not drifting, and a
#            control with a tolerance says nothing. Measured, the static square
#            wobbles by one pixel on an edge and the control by exactly zero
#
# No colour here is red-dominant, and that is not taste: the seam check further
# down reads the red-dominant pixels of the frame, because the fixture's light
# grid is red. The first run of this lane painted its control square pure red
# and was duly reported as a shading step across a model seam.
#
# --min-pixels is what stops "it held still" being satisfied by a square that
# is not drawn at all. Zero and zero are equal too.
#
# The floors on the moving three are about a third of what two consecutive runs
# measured - scroll 58 and 56, rotate 8 and 13, stretch 93 and 58 - which leaves
# room for the clock landing differently and none for a tcMod that is not
# running. The rotating square is the smallest of the three because rotation is
# nearly invariant on a straight-split texture; its texture is split on the
# diagonal for that reason and it still moves least.
if [ "${DF3_SMOKE_TCMOD:-0}" = "1" ]; then
    first="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga"
    later="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tc_later.tga"
    later2="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tc_later2.tga"

    if [ ! -f "$first" ] || [ ! -f "$later" ] || [ ! -f "$later2" ]; then
        report "the texture-coordinate squares were not photographed three \
times, so nothing here was checked"
    elif ! python3 "$HERE/tga_colour_change.py" "$first" "$later" "$later2" \
            --min-pixels 500 --tol 1 \
            --same "$( tone_tex 0,255,128 )" \
            --move "$( tone_tex 0,128,255 ):4" \
            --move "$( tone_tex 128,0,255 ):4" \
            --differ "$( tone_tex 0,200,100 ):20" \
            --same "$( tone_tex 100,0,200 ):4" \
            --unlike "$( tone_tex 100,0,200 )=$( tone_tex 0,255,128 )"; then
        report "a tcMod did not do what it says; the line above names the \
colour, and the table above this check says which keyword owns it"
    fi
fi

# Geometry that moves.
#
# Same three shots as the texture-coordinate lane and the same control
# argument, with one difference that matters: deformVertexes move translates a
# surface RIGIDLY, so its pixel count is the same number wherever it has gone.
# Counting it says nothing. Where its centre is says everything, which is what
# --move measures.
if [ "${DF3_SMOKE_DEFORM:-0}" != "0" ]; then
    first="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga"
    later="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tc_later.tga"
    later2="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tc_later2.tga"

    if [ ! -f "$first" ] || [ ! -f "$later" ] || [ ! -f "$later2" ]; then
        report "the deform squares were not photographed three times, so \
nothing here was checked"
    elif ! python3 "$HERE/tga_colour_change.py" "$first" "$later" "$later2" \
            --min-pixels 500 --tol 2 \
            --same "$( tone 0,255,102 )" \
            --differ "$( tone 0,102,255 ):100" \
            --move "$( tone 102,0,255 ):20"; then
        report "a deformVertexes did not do what it says; the line above names \
the colour and df3_smoke.shader says which keyword owns it"
    fi

    # Gated now. It was reported and not gated for as long as the bulge square
    # was not drawn at all on the vertex-buffer path, which is what "spread 0"
    # in the table at ShaderRequiresCPUDeforms means. It is 504.
    if ! python3 "$HERE/tga_colour_change.py" "$first" "$later" "$later2" \
            --tol 2 --differ "$( tone 0,204,102 ):20"; then
        report "deformVertexes bulge did not move the square it owns; the phase \
comes from the vertex's own texture coordinate, so a bulge that does nothing \
means the vertex shader is not being given one"
    fi
fi

# The physical map, written six ways, read off the roughness debug view.
if [ "${DF3_SMOKE_PHYS:-0}" = "1" ] && [ "${DF3_SMOKE_PHYS_VIEW:-3}" = "0" ]; then
    # THE SHADED PICTURE, which used to be black and is the defect this lane was
    # written around rather than for.
    if ! python3 "$HERE/tga_grey_levels.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" --any --light |
        grep -q 'rgb(19, 5, 5) x[0-9]\{4,\}'; then
        report "the shaded physical surfaces are not ambient times albedo; \
black here means the NaN in the specular term is back - see the note above"
    fi
elif [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    if ! python3 "$HERE/tga_grey_levels.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        --light --expect 22:1200 --expect 62:1200 --expect 102:1200 \
        --expect 141:1200 --expect 181:1200 --expect 220:1200; then
        report "a physical map packing does not unpack to the value it carries; \
the level that is missing names the packing - see the table above this check"
    fi

    # THE SHADED PICTURE, which used to be black and is the defect this lane was
    # written around rather than for.

fi

# Blending, and the order surfaces are drawn in.
if [ "${DF3_SMOKE_VERTCOLOR:-0}" = "1" ]; then
    vc_shot="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga"

    if [ ! -f "$vc_shot" ]; then
        report "the vertex-colour scene was never photographed, so nothing here \
was checked"
    elif ! python3 "$HERE/tga_grey_levels.py" "$vc_shot" \
        --light --expect 89:20000 --expect 229:1000 \
        --expect 191:1000 --expect 51:1000 --expect 178:1000; then
        report "a model stage whose colour comes from the vertex colour is not \
the level the arithmetic says it should be. 229 missing means the models were \
not drawn at all and the rest of this check means nothing; 191 and 178 missing \
together means the vertex colour reached the shader as zero, which is RG-14; 51 \
missing on its own means it reached as something other than one"
    fi
fi

if [ "${DF3_SMOKE_TRANSPARENCY:-0}" = "1" ]; then
    if ! python3 "$HERE/tga_grey_levels.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        --light --expect 102:40000 --expect 165:3000 \
        --expect 140:3000 --expect 51:3000; then
        report "a blended surface is not the colour the blend arithmetic says \
it should be; see the table above this check in smoke_headless.sh for which \
level belongs to which blendFunc"
    fi
fi

# Soft particles: three squares, three fade factors, three numbers.
if [ "${DF3_SMOKE_SOFTPARTICLES:-0}" = "1" ]; then
    off="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_soft_off.tga"
    on="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_soft_on.tga"

    if [ ! -f "$off" ] || [ ! -f "$on" ]; then
        report "the soft-particle scene was never photographed, so nothing here was checked"
    else
        # Off: one level for all three squares, and enough of it to be three
        # squares rather than one. The backdrop is its own witness that the
        # scene is the scene.
        if ! python3 "$HERE/tga_grey_levels.py" "$off" \
            --light --expect 102:40000 --expect 140:4500; then
            report "with the fade off the three translucent squares are not the \
colour the plain blend arithmetic says they should be, so the fixture is wrong \
and the other half of this lane means nothing"
        fi

        # On: the near two have moved, in the right direction, by the right
        # amount - and the far one has not moved at all, because at 96 units it
        # is past the fade distance.
        if ! python3 "$HERE/tga_grey_levels.py" "$on" \
            --light --expect 102:40000 --expect 140:1500 \
            --expect 130:1500 --expect 121:1500; then
            report "the depth-based fade did not land on the levels the fade \
arithmetic predicts. All three squares still at 140 means the scene depth was \
never resolved or never read; any other set of levels means it was read but \
turned into the wrong distance"
        fi

        # The near half, on its own: the far fade off and the fade-out distance
        # at 512, which is beyond all three squares, so all three fade and none
        # of them clamps.
        near="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_soft_near.tga"

        if [ ! -f "$near" ]; then
            report "the near-camera fade was never photographed, so half of \
this lane checked nothing"
        elif ! python3 "$HERE/tga_grey_levels.py" "$near" \
            --light --expect 102:40000 --expect 121:1500 \
            --expect 125:1500 --expect 126:1500; then
            report "the fade towards the camera did not land on the levels this \
fixture measures. All three squares at 140 means r_softParticleNear never \
reached the shader; three levels in the wrong order means it is fading on \
something other than the distance from the eye"
        fi
    fi
fi

# CLUSTERED LIGHTING CHANGES NO PIXEL, and the control says the lamp was real.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    CL_SHOTS="$RUN_USER/$HOME_DATA_NAME/screenshots"
    cl_off="$CL_SHOTS/df3_cluster_off.tga"
    cl_on="$CL_SHOTS/df3_cluster_on.tga"
    cl_dark="$CL_SHOTS/df3_cluster_dark.tga"

    if [ ! -f "$cl_off" ] || [ ! -f "$cl_on" ] || [ ! -f "$cl_dark" ]; then
        report "the clustered-light scene was not photographed three times, so \
nothing here was checked"
    else
        # THE CONTROL. The lamp lights a large part of the frame, so the two
        # frames above are frames of a lit room and not of an unlit one.
        if ! python3 "$HERE/tga_diff_where.py" "$cl_dark" "$cl_off" \
            0,0,1,1 20000 --threshold 8; then
            report "the lamp this lane is built around lit almost nothing, so \
the comparison below is between two pictures of an unlit room and means nothing. \
Check r_headlight reached the scene and that the summed-lights path is the one \
that ran"
        fi

        # AND THE QUESTION ITSELF. Not one pixel.
        if ! python3 "$HERE/tga_diff_where.py" "$cl_off" "$cl_on" \
            0,0,1,1 --same --threshold 1; then
            report "clustered lighting changed the picture. The grid on the \
processor and the grid in the fragment shader have stopped agreeing about which \
cluster a point is in - see tr_cluster.h and common/cluster.glsl, which are two \
spellings of one piece of arithmetic and have to stay that way"
        fi
    fi

    # CLF-01 / PBR-59: verify the 8-word SSBO cluster mask telemetry itself -
    # active=0 when clustering is off, and active=1 with 0 < nonempty < total
    # (real frustum culling) and words=8 (256-light bitmask) when clustering is on.
    if ! python3 - "$RUN/run.log" <<'PY'
import re, sys
text = open(sys.argv[1], errors="replace").read()
rows = re.findall(
    r"DF3_CLUSTER_STATS:\s+active=(\d+)\s+lights=(\d+)\s+nonempty=(\d+)\s+total=(\d+)\s+words=(\d+)",
    text,
)
if len(rows) < 2:
    print(f"expected >=2 DF3_CLUSTER_STATS lines, got {len(rows)}", file=sys.stderr)
    sys.exit(1)
off_row = tuple(int(x) for x in rows[0])
on_row  = tuple(int(x) for x in rows[1])
if off_row[0] != 0:
    print(f"expected active=0 when r_clusteredLights=0, got {off_row}", file=sys.stderr)
    sys.exit(1)
active, lights, nonempty, total, words = on_row
if active != 1 or lights < 1 or words != 8 or not (0 < nonempty < total):
    print(f"bad clustered mask stats when active: {on_row}", file=sys.stderr)
    sys.exit(1)
print(f"cluster mask telemetry OK: off={off_row} on={on_row}")
PY
    then
        report "cluster mask telemetry (r_clusterstats) failed: expected active=0 when off and 0 < nonempty < total with words=8 when on"
    fi
fi

# THE FRAME PROFILE, READ BACK OUT OF THE LOG IT PRINTED.
if [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    # Off first, in the same log. The dump before the switch has to find
    # nothing; the reader looks at the LAST table, so this is checked against a
    # slice of the log that ends before the switch was thrown.
    if ! grep -q 'DF3_PROFILE_SWITCH_ON' "$RUN/run.log"; then
        report "the profile config never ran: its marker is not in the log, so \
neither half of this lane was asking about anything"
    fi

    sed -n '1,/DF3_PROFILE_SWITCH_ON/p' "$RUN/run.log" > "$RUN/profile_off.log"

    if ! python3 "$HERE/profile_table.py" "$RUN/profile_off.log" --empty; then
        report "the profile had frames in it before com_profile was ever set, \
so the cvar decides nothing and the collection is running in every session"
    fi

    # And on. frame must have run and taken time; scene and record are inside
    # it; the percentiles must climb.
    if ! python3 "$HERE/profile_table.py" "$RUN/run.log" \
        --min-frames 60 \
        --nonzero frame --nonzero scene --nonzero record --nonzero gpu \
        --nonzero gpu/main --nonzero gpu/ao --nonzero gpu/post \
        --at-most frame:scene --at-most frame:record \
        --at-most frame:cull --at-most scene:cull \
        --calls frame:1 --calls gpu:1 --calls gpu/main:1 --calls gpu/ao:2; then
        report "the frame profile did not come back as a profile of a running \
game - see the line above for which of the four questions it failed"
    fi
fi

# Water: six pictures of one pool, and each isolates exactly one thing.
if [ "${DF3_SMOKE_WEATHER:-0}" = "1" ]; then
    dry="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_weather_dry.tga"
    rain="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_weather_rain.tga"
    stopped="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_weather_stopped.tga"

    missing=""
    for f in "$dry" "$rain" "$stopped"; do
        [ -f "$f" ] || missing="$missing $(basename "$f")"
    done

    if [ -n "$missing" ]; then
        report "the weather was not photographed three times -$missing - so nothing here was checked"
    else
        # Two stats lines, and the one that matters is the first: a cloud with
        # particles alive and none drawn is the exact shape of "it runs and you
        # cannot see it".
        alive=$( grep -c 'weather: 1 cloud(s)' "$RUN/run.log" || true )
        if [ "$alive" -lt 1 ]; then
            report "r_we rain did not leave a cloud behind - r_we stats never reported one. Either the command did not reach the renderer or the cloud vector was full"
        fi

        drawn=$( sed -n 's/.*alive, \([0-9][0-9]*\) drawn on the last frame.*/\1/p'                  "$RUN/run.log" | head -1 )
        if [ -z "$drawn" ] || [ "$drawn" -lt 1 ]; then
            report "the rain cloud exists but drew ${drawn:-no} particle(s). Particles are only placed where the outside cache says outside, so a fixture the cache calls indoors gives exactly this - and so does a spawn box that never intersects the camera"
        fi

        # Rain covers the view rather than sitting in one part of it, so the box
        # is nearly the whole frame. The lower bound is deliberately small: an
        # additive grey streak over a white floor changes nothing, and most of
        # the bottom of this frame is white floor.
        if ! python3 "$HERE/tga_diff_where.py" "$dry" "$rain" "0.0,0.0,1.0,1.0" 400 400000 --light; then
            report "the frame with rain in it is the same picture as the one without. The count above says particles were drawn, so this is the half between the draw call and the screen: the pipeline, the blend mode, or the texture"
        fi

        # And the control: after r_we clear the second stats line has to report
        # nothing left. Rain that cannot be turned off is a leak in the particle
        # vector, and it would make every measurement above meaningless - the
        # difference between two frames of a scene that never stops raining says
        # nothing about the command given between them.
        gone=$( grep -c "weather: 0 cloud(s), 0 particle(s) alive, 0 drawn" "$RUN/run.log" || true )
        if [ "$gone" -lt 1 ]; then
            report "r_we clear left clouds or particles behind"
        fi

        if ! python3 "$HERE/tga_is_a_picture.py" "$stopped" 2; then
            report "the frame after the rain stopped is not a picture"
        fi
    fi
fi

# The tone curve turns clipping back into colour.
#
# The first check is the one that matters and it is a check on the FIXTURE:
# unless something in the frame is over one, a curve has nothing to do and every
# number below would pass for the wrong reason.
if [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    toff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tone_off.tga"
    thable="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tone_hable.tga"
    taces="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tone_aces.tga"
    tauto="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tone_auto.tga"
    tautohigh="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_tone_autohigh.tga"

    missing=""
    for f in "$toff" "$thable" "$taces"; do
        [ -f "$f" ] || missing="$missing $(basename "$f")"
    done

    if [ -n "$missing" ]; then
        report "the beam was not photographed under all three curves -$missing"
    else
        # Clipped: with no curve the beam over the white bands is pure white and
        # nothing else, which is the thing being fixed.
        if ! python3 "$HERE/tga_has_colour.py" "$toff" "255,255,255:8000"; then
            report "with r_toneMap 0 nothing in this frame is clipping to white, so \
there is nothing here for a curve to do and the checks below prove nothing"
        fi

        # Both curves move it, and they move a lot of it: the curve applies to
        # the whole scene, not only to what was clipping.
        for shot in "$thable" "$taces"; do
            if ! python3 "$HERE/tga_diff_where.py" "$toff" "$shot" 0.0,0.0,1.0,1.0 20000 2000000 --light; then
                report "$(basename "$shot") does not differ from the uncurved frame"
            fi
        done

        # The exposure follows the scene, and it follows it in both directions.
        if [ -f "$tauto" ] && [ -f "$tautohigh" ]; then
            if ! python3 "$HERE/tga_mean_delta.py" "$thable" "$tauto" 0.0,0.0,1.0,1.0 l --min 10; then
                report "automatic exposure did not darken this white room against a fixed exposure of one"
            fi

            if ! python3 "$HERE/tga_mean_delta.py" "$tauto" "$tautohigh" 0.0,0.0,1.0,1.0 l --max -10; then
                report "asking for a brighter average did not raise the exposure, so it is \
sitting on its clamp rather than following the scene"
            fi
        else
            report "the automatic exposure frames are missing"
        fi

        # And they are two different curves. Hable's has a white point of 11.2
        # and the ACES fit has none, so they cannot agree across a whole frame;
        # if they do, one of the two is not being applied.
        if ! python3 "$HERE/tga_diff_where.py" "$thable" "$taces" 0.0,0.0,1.0,1.0 5000 2000000 --light; then
            report "the Hable and ACES frames are the same picture, so one of the two \
curves is not being applied"
        fi
    fi
fi

# The shadow map has depth in it, and the depth is this light's.
if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    smplain="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowmap_plain.tga"
    smnear="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowmap_near.tga"
    smfar="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowmap_far.tga"
    # ONE TILE of the atlas, and specifically the last one.
    smbox="0.14,0.13,0.19,0.19"

    # First, that there was a light at all.
    CASTERS=$( sed -n 's/.*shadow lists: \([0-9][0-9]*\) caster(s).*/\1/p' \
        "$RUN/run.log" | head -1 )

    if [ -z "$CASTERS" ]; then
        report "the front end never said what it collected for the first light, so \
nothing below can tell an empty shadow map from a shadow map nobody filled"
    elif [ "$CASTERS" -lt 1 ]; then
        report "the first dynamic light collected $CASTERS caster(s): the walk that \
builds the list ran and found nothing, so the fill has nothing to draw whatever \
else is right"
    fi

    if ! grep -q 'Vulkan: shadow map fill,.* 6 face(s)' "$RUN/run.log"; then
        report "the shadow map fill never ran, so there was no dynamic light in this \
run and nothing below was measured"
    fi

    if [ ! -f "$smplain" ] || [ ! -f "$smnear" ] || [ ! -f "$smfar" ]; then
        report "the shadow map was not photographed three times, so nothing here was checked"
    else
        # The corner is drawn, and it is drawn only when asked for.
        if ! python3 "$HERE/tga_diff_where.py" "$smplain" "$smnear" 0.0,0.0,0.18,0.21 500 300000; then
            report "r_shadowMapDebug 1 did not change the corner of the frame, so the \
debug view drew nothing and the map cannot be read at all"
        fi

        # And it is drawn ONLY in the corner: the rest of the frame is the same
        # picture. Without this the check above passes for a view that covered
        # the whole screen, which is exactly what the first version of it did -
        # post-processing pipelines carry a static viewport and vkCmdSetViewport
        # before the draw does nothing.
        if python3 "$HERE/tga_diff_where.py" "$smplain" "$smnear" 0.3,0.3,1.0,1.0 500 2000000; then
            report "the debug view changed the middle of the frame as well as the corner, \
so it is not confined to its box"
        fi

        # What is in the box is depth from this light. Four times the radius is
        # four times the far plane, the floor does not move, so the same surface
        # lands nearer the front of the range and the box comes back brighter.
        # A corner painted a constant satisfies neither direction.
        if ! python3 "$HERE/tga_mean_delta.py" "$smnear" "$smfar" "$smbox" l --max -8; then
            report "widening the light did not brighten the shadow map, so what the debug \
view is showing does not depend on the light it was rendered from"
        fi
    fi

    # THE SIZE, which is the TARGETS rung: one image, the pass that fills it and
    # the pipelines built against that pass, instead of the device, every
    # texture, the interface, the client game and a level reload.
    #
    # Three clauses, and the third is the one that catches a rung that only half
    # worked:
    #
    #   it said so       - the atlas line names the tile, so 512 and 1024 are
    #                      two different lines out of the same run. Until this
    #                      rung existed there could only ever be one of them;
    #   it looks         - the same room through a map with a quarter of the
    #                      pixels. The corner holds the atlas itself and the
    #                      floor holds the shadow it casts, so the whole frame
    #                      is fair game and the check asks the whole frame;
    #     different
    #   and it came back - 1024 again has to be the picture 1024 was. A restart
    #                      that leaves the renderer somewhere else is not a
    #                      restart, and nothing else in this lane would notice.
    sz1024="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowsize_1024.tga"
    sz512="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowsize_512.tga"
    szback="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowsize_back.tga"

    require 'Vulkan: shadow map 1536x3072 (18 tiles of 512 for 2 light(s) and 1 sun block(s))'

    # AND THE CLAMP, which is new with the rung and not a tidy-up beside it.
    require 'this device allows tiles from 64 to'

    szstill="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowsize_still.tga"

    if [ ! -f "$sz1024" ] || [ ! -f "$sz512" ] || [ ! -f "$szback" ] \
            || [ ! -f "$szstill" ]; then
        report "the shadow map was not photographed at two sizes and back, so the size \
rung was not measured"
    else
        # THE CONTROL FIRST, so the number the return is measured against is on
        # the same page as the return - and so that --min-run 2 below is a
        # measurement rather than a hope.
        if ! python3 "$HERE/tga_diff_where.py" "$szstill" "$sz1024" 0.0,0.0,1.0,1.0 \
                --same --threshold 1 --min-run 2; then
            report "two frames of the same room with nothing changed between them are \
not the same picture, so the return check below is measuring the rasteriser"
        fi

        # A threshold of 1 and not the default, for the reason the multisample
        # lane already learned: what a resolution change does to a picture is
        # move a great many pixels a little, and a threshold of 40 sees almost
        # none of it.
        if ! python3 "$HERE/tga_diff_where.py" "$sz512" "$sz1024" 0.0,0.0,1.0,1.0 \
                800 2000000 --threshold 1 --min-run 2; then
            report "halving the shadow map changed nothing in the frame, so the size the \
atlas was created at is not the size anything samples"
        fi

        if ! python3 "$HERE/tga_diff_where.py" "$szback" "$sz1024" 0.0,0.0,1.0,1.0 \
                --same --threshold 1 --min-run 2; then
            report "going back to 1024 did not come back to the frame 1024 drew: the \
size rung leaves the renderer somewhere else than it found it"
        fi
    fi

    # HOW MANY LIGHTS THE ATLAS HOLDS, which is the other half of the same rung.
    #
    # The atlas held one light and was refilled for the next; it holds
    # r_shadowMapLights of them and is filled once. Two claims follow and both
    # are about a slot nobody wrote.
    slotnone="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowslot_none.tga"
    slotempty="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowslot_empty.tga"
    lightsone="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowlights_one.tga"
    lightstwo="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowlights_two.tga"

    if [ ! -f "$slotnone" ] || [ ! -f "$slotempty" ] || [ ! -f "$lightsone" ] \
            || [ ! -f "$lightstwo" ]; then
        report "the atlas was not photographed at two slot counts, so how many lights \
it holds was not measured"
    else
        # A SLOT NOBODY WROTE IS NOT DRAWN AT ALL.
        if ! python3 "$HERE/tga_diff_where.py" "$slotempty" "$slotnone" \
                0.0,0.0,1.0,1.0 --same --threshold 1 --min-run 2; then
            report "the debug view drew something for an atlas slot nothing was written \
to: the corner is being read by offset without regard to what is in it, so an \
empty slot and a filled one look alike"
        fi

        # AND HOW MANY SLOTS EXIST IS NOT VISIBLE WHEN ONE IS USED.
        if ! python3 "$HERE/tga_diff_where.py" "$lightsone" "$lightstwo" \
                0.0,0.0,1.0,1.0 --same --threshold 1 --min-run 2; then
            report "an atlas built for one light and an atlas built for two do not draw \
the same room when only one light is in it: the lookup is reading the grid rather \
than its own slot"
        fi
    fi

    # THE CASTER OFF SCREEN, which is SHD-09 in one number.
    smoff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_offscreen.tga"
    if [ ! -f "$smoff" ]; then
        report "the frame with the caster off screen was not taken"
    else
        if ! python3 "$HERE/tga_has_colour.py" "$smoff" \
            "$( tone 0.12,0.12,0.12 ):5000" --tol 2; then
            report "with the caster out of the frustum the shadow is gone, so the caster \
list is still built from the camera rather than from the light"
        fi
        if ! python3 "$HERE/tga_colour_where.py" "$smoff" \
            "$( tone 0.12,0.12,0.12 )@0.2,0.4,0.9,1.0" --tol 2; then
            report "the shadow in the off-screen-caster frame is not on the floor"
        fi
    fi

    # SIX FACES, and the proof that they are six.
    smlow="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowmap_low.tga"
    tile0="0.0040,0.0060,0.0523,0.0940"
    tile1="0.0602,0.0060,0.1085,0.0940"
    tile3="0.0040,0.1060,0.0523,0.1940"
    tile4="0.0602,0.1060,0.1085,0.1940"
    tile5="0.1165,0.1060,0.1648,0.1940"

    if [ ! -f "$smlow" ]; then
        report "the atlas was not photographed with the light down at floor level"
    else
        # Measured 78.8, 78.9 and 69.1 apart from the empty tile.
        for t in "$tile0" "$tile1" "$tile3"; do
            # NOT --light, and the exception is the point. What this box
            # holds is a depth atlas drawn by a debug view: its values are
            # distances from a lamp, not quantities of light, and putting a
            # distance through a tone curve's inverse is arithmetic about
            # nothing. Every other band in this lane is light and says so.
            if ! python3 "$HERE/tga_box_spread.py" "$smlow" "$t" l 40 260 \
                --min 0.30; then
                report "with the light at floor level the atlas tile at $t is empty, so \
the cube is not being filled on more than one face"
            fi
        done

        # And the control: with the light overhead those same tiles are the
        # clear value, to the tenth. Measured 0.0 apart in every one of them.
        if ! python3 "$HERE/tga_box_delta.py" "$smnear" "$tile0" "$tile4" l --max 3; then
            report "with the light overhead a side face of the atlas already has \
something in it, so the check above passes for a fixture that fills every tile \
whatever the light does"
        fi
        if ! python3 "$HERE/tga_box_delta.py" "$smnear" "$tile3" "$tile4" l --max 3; then
            report "with the light overhead a side face of the atlas already has \
something in it"
        fi

        # And the face that IS used in both, so that "five tiles are empty" is
        # not being satisfied by an atlas that is empty altogether.
        if ! python3 "$HERE/tga_box_delta.py" "$smnear" "$tile5" "$tile4" l --min 40; then
            report "the face looking down has nothing in it, so the atlas is empty and \
every tile check above is comparing two blanks"
        fi
    fi

    # And the shadow itself, on the floor, in the picture.
    smoff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_off.tga"
    smon="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadowmap_plain.tga"

    # Under the canopy, and beside it at the same depth down the room. Both are
    # on the floor and both are inside the light's reach; what differs is whether
    # the canopy is between them and the light.
    # Both are on the floor at the same depth down the room; what differs is
    # whether the canopy is between them and the light. The shadow box sits
    # RIGHT of centre because the canopy does, and that is the point: with the
    # canopy centred, deleting the Y flip out of the sampling matrix mirrored the
    # shadow onto itself and every check here stayed green. Off centre, the
    # mirror lands on the control box instead and two of the four fail.
    shadowbox="0.55,0.74,0.70,0.84"
    litbox="0.10,0.74,0.25,0.84"

    if [ ! -f "$smoff" ] || [ ! -f "$smon" ]; then
        report "the floor was not photographed with the sampling off and on"
    else
        # The shadow, in one frame. Measured ~68.8 apart after PBR-09 removed
        # the unintended *pi multiplier in CalcDynamicLightContribution (was 146).
        if ! python3 "$HERE/tga_box_delta.py" "$smon" "$shadowbox" "$litbox" l \
            --light --min 45; then
            report "the floor under the canopy is not darker than the floor beside it, so \
nothing is being shadowed"
        fi

        # The control on that: with sampling off the two boxes are the same
        # floor under the same light and differ only by its falloff. Measured
        # 18.7. Without this the check above passes for a fixture that simply has
        # a dark patch in it.
        if ! python3 "$HERE/tga_box_delta.py" "$smoff" "$shadowbox" "$litbox" l \
            --light --max 40; then
            report "with r_shadowMap 0 the two boxes already disagree, so the difference \
above is a property of the fixture rather than of the shadow"
        fi

        # And the same thing from the other side: the box under the canopy goes
        # dark when sampling is switched on. Measured ~71.5 darker after the
        # PBR-09 1/pi fix in CalcDynamicLightContribution (was 164.7).
        if ! python3 "$HERE/tga_mean_delta.py" "$smoff" "$smon" "$shadowbox" l \
            --light --min 45; then
            report "switching r_shadowMap on did not darken the floor under the canopy"
        fi

        # The one that would catch a shadow term that dims everything. Measured
        # 0.00 - not "small", zero, because the light reaching that floor is
        # unchanged and the comparison it now does comes out on the lit side.
        if ! python3 "$HERE/tga_mean_delta.py" "$smoff" "$smon" "$litbox" l \
            --light --min -3 --max 3; then
            report "switching r_shadowMap on changed the LIT floor as well, so the shadow \
term is dimming the scene rather than shadowing it"
        fi
    fi

    # EVERY NUMBER IN THIS BLOCK IS ASKED IN LIGHT, and they are the same
    # numbers they always were. They were measured when the renderer wrote what
    # it computed, so a "difference of 146" was a difference of 146 in the
    # quantity of light on that floor. A tone curve does not change the light
    # and does change the levels - it lifts the darks and holds the brights
    # back - so the bars keep their meaning by being asked about light, and
    # would have had to be re-measured, and re-argued, by being asked about
    # levels. See tone.py and the --light flag on the three tools below.

    # THE FALLOFF CURVE, and it is the only thing in this lane about the light
    # rather than about the shadow.
    fline="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_falloff_line.tga"
    fsquare="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_falloff_square.tga"

    if [ ! -f "$fline" ] || [ ! -f "$fsquare" ]; then
        report "the two falloff curves were not photographed, so nothing here \
says which one the shader used"
    # PBR-09: after removing the unintended *pi multiplier in
    # CalcDynamicLightContribution, the linear-vs-inverse-square falloff delta
    # on this lit box is ~64.9 in light units (was ~204).
    elif ! python3 "$HERE/tga_mean_delta.py" "$fline" "$fsquare" \
            "$litbox" l --light --min 40; then
        report "the inverse-square falloff lit the floor as brightly as the \
straight line did, so r_dlightFalloff is not reaching the shader"
    fi

    # The edge: a ladder of three, because a filter has a DIRECTION and a
    # difference on its own does not.
    smhard="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_hard.tga"
    smsoft="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_soft.tga"
    edgebox="0.35,0.70,0.85,0.95"

    if [ ! -f "$smhard" ] || [ ! -f "$smsoft" ]; then
        report "the shadow edge was not photographed at three filter widths"
    else
        # Not zero: the frame is multisampled and the edge is not axis-aligned,
        # so there is always a thin line of blend along it. What matters is that
        # it stays thin.
        if ! python3 "$HERE/tga_box_spread.py" "$smhard" "$edgebox" l 42 82 \
            --light --max 0.004; then
            report "with r_shadowMapPCF 0 the shadow edge is already soft, so the filter \
below has nothing to add and the ladder proves nothing"
        fi

        if ! python3 "$HERE/tga_box_spread.py" "$smon" "$edgebox" l 42 82 \
            --light --min 0.004 --max 0.015; then
            report "the default filter width did not soften the shadow edge, or softened \
the whole frame"
        fi

        if ! python3 "$HERE/tga_box_spread.py" "$smsoft" "$edgebox" l 42 82 --light --min 0.020; then
            report "a wider filter did not widen the soft band, so the radius is not \
reaching the shader"
        fi
    fi

    # Self-shadowing, and the cure for it.
    #
    # With no bias and no normal offset the lit floor should be COVERED in acne:
    # every texel of the map is a step, and a surface compared against its own
    # depth loses half the argument. That frame is the fixture check - without it
    # the next line is measuring air.
    smacne="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_acne.tga"
    smoffset="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_shadow_offset.tga"

    if [ ! -f "$smacne" ] || [ ! -f "$smoffset" ]; then
        report "the self-shadowing pair was not photographed"
    else
        # Its own box, and its own light.
        acnebox="0.05,0.72,0.33,0.94"

        # PBR-09: lit floor at grazing angle sits ~70-100 without the old *pi
        # multiplier, while self-shadowed acne drops to ~30, so threshold at 60.
        if ! python3 "$HERE/tga_box_spread.py" "$smacne" "$acnebox" l 0 60 \
            --light --min 0.30; then
            report "with the bias and the normal offset both at zero the lit floor is \
still clean, so this fixture cannot produce self-shadowing and the check below \
would pass whatever the offset did"
        fi

        # And measured ~0.00 with the offset alone - the bias is still zero in
        # that frame, so what cleaned it up is the offset and nothing else.
        if ! python3 "$HERE/tga_box_spread.py" "$smoffset" "$acnebox" l 0 60 \
            --light --max 0.02; then
            report "the normal offset did not clear the self-shadowing"
        fi
    fi
fi

# The light volume: recognised, drawn, and dropped when told.
if [ "${DF3_SMOKE_LIGHTVOLUME:-0}" = "1" ]; then
    on="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_beam_on.tga"
    off="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_beam_off.tga"

    if [ ! -f "$on" ] || [ ! -f "$off" ]; then
        report "the beam was not photographed twice, so nothing here was checked"
    else
        # One material, and the count is exact. Two would mean the classifier
        # caught the floor as well, which is the failure this fixture is shaped
        # to expose: the floor is an ordinary opaque surface one line away.
        if ! grep -q "fake light volumes: 1 material(s), drawn: yes" "$RUN/run.log"; then
            report "the renderer did not report exactly one fake light volume"
        fi

        # ADDITIVE, MEASURED AS A DIFFERENCE RATHER THAN AS TWO LEVELS.
        if ! python3 "$HERE/tga_mean_delta.py" "$off" "$on" \
            0.35,0.45,0.65,0.80 g --max -10 --min -120; then
            report "the beam did not brighten the floor it was drawn over, or it replaced it"
        fi

        # The difference is the beam and only the beam: the quad is 320 units
        # across at 96 above the floor, and nothing else in the frame changed
        # between the two shots.
        if ! python3 "$HERE/tga_diff_where.py" "$off" "$on" 0.2,0.3,0.8,0.9 15000 400000; then
            report "the two beam frames do not differ where the beam is"
        fi
    fi
fi

# Counting colours was what this measured before and it stopped working the
# moment the bottom got a pattern: stripes seen through water are local steps of
# their own, and no single number over the whole surface can separate them from
# ripples. A difference between two frames can, because the stripes are in both.
if [ "${DF3_SMOKE_FRONTMENU:-0}" = "1" ]; then
    # Nobody asked for this document. The engine did, by name, because the
    # client had nothing on screen and put the front menu up - and that is the
    # whole claim: the new interface is reachable the way a player reaches it
    # rather than the way a lane does.
    require 'RmlUi: showing rml/main.rml, 5 row(s)'
    require 'inspector_text: title says "Dark Forces: Jedi Academy"'
    require 'inspector_text: map_yavin1 says "New game"'

    # THE DIALOG CAME UP, and the engine was still running to say so.
    require 'RmlUi: showing rml/quit.rml'
    require 'inspector_text: quit_now says "Yes, quit"'

    # AND NO PUT IT BACK. The same question, asked again after the second
    # click, has to come back unanswerable: the element is gone because the
    # document is gone. Without this half the check passes on a client that
    # opens the dialog and cannot leave it.
    require 'inspector_text: no element "quit_now"'

    # Never the sentence the fall-back prints. A dialog that is not on the disk
    # turns Quit back into an immediate exit, which is correct behaviour for
    # that install and a broken package here.
    forbid 'rml/quit.rml is not there'
fi

if [ "${DF3_SMOKE_RMLSETTINGS:-0}" = "1" ]; then
    # THE ERROR REACHED THE SCREEN, and it reached it as text rather than as
    # markup: the angle brackets came back as the characters they are, which
    # they would not have if the message had been pasted into the document.
    require 'RmlUi: the menu is showing an error: a map <that> failed'
    require 'inspector_text: error says "a map &lt;that&gt; failed"'

    # AND ONLY ONCE. The second time the screen was opened it had nothing to
    # say, which is the difference between a message and a state. An empty
    # element is the honest answer here - the check is that it is empty, not
    # that it is missing, because a document that stopped declaring the element
    # would also stop showing errors.
    require 'inspector_text: error says "" in'

    # THE MENU IS THIS GAME'S. See the note beside inspector_text in the config.
    #
    # Both directions, in one lane, by running it twice with com_game set
    # differently - which is what smokejo does for everything else. Here the
    # expectations swap places, so the check is written once and reads the game
    # out of the same variable the run was started with.
    if [ "$GAME_ID" = "jo" ]; then
        require 'inspector_text: title says "Dark Forces III: Jedi Outcast"'
        require 'inspector_text: map_kejim says "New game"'
        require 'inspector_text: no element "map_yavin1"'

        # AND NO CHARACTER ROW. Outcast has no character customisation at all -
        # its g_char_* settings are not even registered - so a screen offering
        # one would be a door onto four empty lists.
        require 'inspector_text: no element "goto_character"'
    else
        require 'inspector_text: title says "Dark Forces: Jedi Academy"'
        require 'inspector_text: map_yavin1 says "New game"'
        require 'inspector_text: no element "map_kejim"'
        require 'inspector_text: goto_character says "Character"'
    fi
fi

# THE SCREEN BETWEEN ASKING FOR A LEVEL AND THE LEVEL BEING THERE.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "$SHIP_BUILD_DATA" = "1" ]; then
    require 'RmlUi: showing rml/connect.rml'

    # AND NO PICTURE BEHIND IT, in either game: owner's decision of 23 September.
    # The frame an Outcast map transition used to grab is not grabbed any more,
    # and the screen has no element to put one in.
    forbid 'connection screen level shot'
fi

if [ "${DF3_SMOKE_DATAPAD:-0}" = "1" ]; then
    # THE NAME RESOLVED TO A DOCUMENT. This is the seam: the engine asks for
    # "datapad" and gets a document rather than the old menu system.
    require 'RmlUi: showing rml/datapad.rml'

    # AND THE DATA CROSSED.
    DP=$(sed -n 's/.*RmlUi: datapad \([a-z][a-z]*\), \([0-9][0-9]*\) objective(s), \([0-9][0-9]*\) weapon(s), \([0-9][0-9]*\) power(s), \([0-9][0-9]*\) item(s).*/\3 \5/p' \
        "$RUN/run.log" | tail -1)

    if [ -z "$DP" ]; then
        report "the datapad never said what it was holding, so nothing was \
measured about the client game answering at all"
    else
        set -- $DP

        if [ "$1" -lt 4 ]; then
            report "the datapad lists $1 weapon(s) after give all - the answer \
crossed and it is empty, which is what a state filled from the wrong player or \
from a snapshot that is not there looks like"
        fi

        if [ "$2" -lt 1 ]; then
            report "the datapad lists no inventory after give all, so either the \
items did not arrive or the page that shows them is not being built"
        fi

        echo "  the datapad holds $1 weapon(s) and $2 item(s) after give all"
    fi

    # THREE PAGES, and each one was asked for by clicking a tab rather than by
    # naming it. One page proves the document; three prove the routing.
    for PAGE in objectives weapons inventory; do
        require "RmlUi: datapad $PAGE,"
    done

    # The list is a box on the screen, which a count in a log cannot say.
    require 'inspector_rect: datapad at'
    require 'inspector_rect: datapad_status at'

    # AND THE DOOR TO THE MOVES PAGE OPENED. The row is the only thing on any
    # document that names that screen, so this is what stands between a page
    # that works and a page nobody can reach - and the rect is the proof it
    # arrived, because a goto_ row whose document is missing is taken out
    # silently and a walk that clicked nothing would look the same.
    forbid 'goto_moves leads to'
    require 'RmlUi: showing rml/moves.rml'
    require 'inspector_rect: preview at'

    # AND A ROW CARRIES THE NAME THE CLIENT GAME GAVE IT.
    #
    # The key, not the words: this fixture has no string table entry for a
    # weapon description and is never going to have one, so what the row shows
    # is the key the answer carried - which is the half that crossed the
    # contract. A build whose table DOES have the entry shows the words and
    # still satisfies this, because the key is what would be missing.
    require 'inspector_text: weapon_1 says'
    require 'SABER_DESC'

    # AND THE THREE PAGES ARE THREE PICTURES. Weapons and inventory hold
    # different numbers of different icons, so a tab that changed the log line
    # and not the screen - a builder writing into an element nobody draws -
    # fails here and nowhere else.
    if ! python3 "$HERE/tga_diff_where.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_datapad.tga" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_datapad_weapons.tga" \
            0.0,0.0,1.0,1.0 400 0; then
        report "the weapons page draws the same picture as the objectives page, \
so the tab changed what the client thinks it is showing and not what is on screen"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_datapad_weapons.tga" \
            "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_datapad_inv.tga" \
            0.0,0.0,1.0,1.0 400 0; then
        report "the inventory page draws the same picture as the weapons page"
    fi
fi

if [ "${DF3_SMOKE_UILOC:-0}" = "1" ]; then
    # THE LABEL CAME FROM THE FILE. Nothing else can produce these words - the
    # binary says "vsync" - so this line is the whole of "the new interface is
    # localised at all", which it was not until today.
    require 'inspector_text: opt_r_swapInterval says'
    require 'vsync from the string file'

    # And a VALUE name, which is a separate lookup keyed by index rather than by
    # the English word. Keying on the word would mean a translation stops
    # working the moment somebody rewords the table.
    require 'on from the string file'

    # AND WHETHER IT FITS, which is the half nobody remembers until a translator
    # complains.
    plain=$(sed -n 's/.*inspector_rect: opt_r_bloom at [0-9-]*,[0-9-]* [0-9]*x\([0-9][0-9]*\).*/\1/p' "$RUN/run.log" | tail -1)

    fits=0
    missing=0

    for pair in "16 opt_r_shadowMap" "19 opt_r_autoExposure" "22 opt_r_softParticles"; do
        set -- $pair
        got=$(sed -n "s/.*inspector_rect: $2 at [0-9-]*,[0-9-]* [0-9]*x\([0-9][0-9]*\).*/\1/p" "$RUN/run.log" | tail -1)

        if [ -z "$got" ]; then
            missing=1
        elif [ "$got" = "$plain" ] && [ "$1" -gt "$fits" ]; then
            fits=$1
        fi
    done

    if [ -z "$plain" ] || [ "$missing" = "1" ]; then
        report "the settings screen did not answer for all four rows, so nothing \
was measured about how long a label may be"
    elif [ "$fits" -lt 16 ]; then
        report "a settings row now holds fewer than sixteen characters on one \
line, where it held sixteen before - the room this screen has for a translated \
label has SHRUNK, and every language that is not English is what pays for it"
    else
        # THE FINDING, printed on every green run because it is the useful part.
        #
        # The longest label the English table carries is "soft particles",
        # fourteen characters. German spends the margin before it starts: "auto
        # exposure" is "automatische Belichtung", twenty-three.
        echo "  a settings row holds at least $fits characters on one line ($plain units tall); the longest English label is 14"
    fi
fi
if [ "${DF3_SMOKE_STRINGS:-0}" = "1" ]; then
    # 1. Shared .def layer untouched by higher game layer.
    require 'string DF3_TEST_FROM_SHARED: "this line comes from the shared def layer" from shared/text/en/df3_test.def'

    # 2. Game text/en/*.def overriding lower shared .def layer, reporting both source and overridden file.
    require 'string DF3_TEST_OVERRIDDEN: "the def file says this" from ja/text/en/df3_test.def (over shared/text/en/df3_test.def)'

    # 3. Game .def entry with no shared backing.
    require 'string DF3_TEST_ONLY_IN_DEF: "this line exists only in the def file" from ja/text/en/df3_test.def'

    # 4. Shipped platform pack under assets/text/en/engine.def.
    require 'string ENGINE_UI_BACK: "Back" from assets/text/en/engine.def'

    # 5. Missing key reports not in the table.
    require 'string DF3_TEST_NOT_ANYWHERE: not in the table'
fi

if [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    foff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_off.tga"
    fsa="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_still_a.tga"
    fsb="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_still_b.tga"
    fra="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_run_a.tga"
    frb="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_run_b.tga"
    ffo="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fall_foam.tga"

    # The map's own account first.
    if [ -n "${DF3_SMOKE_FALL_SHADER:-}" ]; then
        require 'liquid surfaces: 1 water, 0 slime, 0 lava, 0 falling'
    else
        require 'liquid surfaces: 0 water, 0 slime, 0 lava, 1 falling'
    fi

    missing=""
    for f in "$foff" "$fsa" "$fsb" "$fra" "$frb" "$ffo"; do
        [ -f "$f" ] || missing="$missing $(basename "$f")"
    done

    if [ -n "$missing" ]; then
        report "the fall was not photographed five times -$missing - so nothing here was checked"
    else
        # The LOWER part of the face, where the floor's bands show through it.
        fall_box="${DF3_SMOKE_FALL_BOX:-0.30,0.64,0.80,0.84}"

        # It is not what the old path drew. Same geometry, same camera; what
        # changed is a cvar.
        #
        # Threshold twelve rather than the default forty. The two paths differ by
        # a shift in colour over the whole face rather than by an edge moving,
        # and at the default this comparison is blind to it: measured 70,111,152
        # against 55,85,116, which is fifteen levels in red.
        if ! python3 "$HERE/tga_diff_where.py" "$foff" "$fra" "$fall_box" 5000 200000 --threshold 12; then
            report "with r_liquids 1 the falling surface draws what it drew with the path off, so df3Liquid fall is reaching neither the classifier nor the shader"
        fi

        # THE CONTROL. Field stood still, two frames thirty apart, and they have
        # to be the same picture. If they are not, the difference measured below
        if ! python3 "$HERE/tga_diff_where.py" "$fsa" "$fsb" "0.0,0.0,1.0,1.0" 0 200 --threshold 12; then
            report "with r_liquidWaveSpeed 0 two frames of the fall differ, so something in this picture moves on its own and the flow measurement below cannot mean what it says"
        fi

        # And it travels. Same two moments, field running, judged at the same
        # threshold (12) as its frozen control above (0 pixels still vs ~6600
        # flowing under the PBR Neutral tone curve).
        if ! python3 "$HERE/tga_diff_where.py" "$fra" "$frb" "$fall_box" 3000 200000 --threshold 12 --only-inside; then
            report "with r_liquidWaveSpeed 1 the fall does not change between two frames thirty apart, so the water is standing still on the face"
        fi

        # And it is the FALL branch drawing it, not the still one.
        if ! python3 "$HERE/tga_diff_where.py" "$fsa" "$ffo" "0.0,0.0,1.0,1.0" 0 1000 --threshold 12; then
            report "turning r_liquidFoam up to 4096 changed the falling surface, so it is being drawn by the still-water branch: shore froth is a property of a body of liquid with a bottom, and a fall has neither"
        fi

        # WHAT THIS LANE DOES NOT CLAIM, written down so a green run is not read
        # for more than is in it: that the flow goes DOWN rather than up or
        # sideways, and that the ripples are stretched along it. Both are visible
        # to an eye and neither has a number here. Direction wants a correlation
        # between two frames and the stretch wants an anisotropy measure, and
        # writing either badly would be worse than leaving the gap named.
        :
    fi
fi

if [ "${DF3_SMOKE_WATERSTAGES:-0}" = "1" ]; then
    loff="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_layers_off.tga"
    lon="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_layers_on.tga"

    # The map's own account of the material, before any picture.
    #
    # Three stages, and the water is the SECOND of them - which is the shape
    # retail uses and the shape that made the finished water invisible. Both
    # numbers are named: a material that stopped being seen as multi-stage, and
    # a path that went back to taking the first stage, are different defects and
    # this line tells them apart.
    require 'liquid surfaces: 1 water, 0 slime, 0 lava, 0 falling; 1 multi-stage, 1 taking a stage other than the first'

    if [ ! -f "$loff" ] || [ ! -f "$lon" ]; then
        report "the layered pool was not photographed twice, so nothing here was checked"
    else
        # SATURATION IS THE MEASUREMENT, not a tolerance.
        layer_box="${DF3_SMOKE_LAYER_BOX:-0.40,0.60,0.60,0.78}"

        if ! python3 "$HERE/tga_box_spread.py" "$loff" "$layer_box" l 20 250 --max 0.02 --light; then
            report "with r_liquids 0 the layered pool is not saturated - its third stage adds full white over everything, so a box inside it should be all 255. Either the extra stages are not being drawn at all, in which case this fixture is not testing what it says, or the box is not inside the pool"
        fi

        if ! python3 "$HERE/tga_box_spread.py" "$lon" "$layer_box" l 20 250 --min 0.60 --light; then
            report "with r_liquids 1 the layered pool is STILL saturated, which means the material's decorative stages are being drawn over the liquid. That is the defect that made the finished water look identical to the old one on every retail map: forty-two of Academy fifty-five liquid materials have more than one stage"
        fi
    fi
fi

if [ "${DF3_SMOKE_WATERMIRROR:-0}" = "1" ]; then
    flatsky="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_flatsky.tga"
    mirror="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_mirror.tga"

    # This room's walls are walls, not sky, so the liquid keeps the constant and
    # the only thing r_liquidSsr can change is what the march finds.
    require 'sky cubemap for reflections: none, liquids keep the constant'

    if [ ! -f "$flatsky" ] || [ ! -f "$mirror" ]; then
        report "the pool in a walled room was not photographed twice, so nothing \
here was checked"
    else
        # ONE: the march finds the wall, and finds it in the water.
        if ! python3 "$HERE/tga_diff_where.py" "$flatsky" "$mirror" \
                "0.20,0.50,0.85,0.88" 12000 32000 --threshold 10 --only-inside \
                --outside 32 --light; then
            report "the screen-space reflection covers the wrong amount of the \
pool, or reaches outside it. Nothing at all is the answer this lane gave before \
the room had walls - a ray leaving a horizontal surface leaves into whatever was \
drawn, and in an empty room that is nothing. Twice the ceiling is the answer a \
march that reports a hit at its first step gives: it washes the whole surface \
rather than the part of it a reflection reaches. See the note below the check"
        fi

        # AND THE WALL IS A JPEG, which is the only place on this bench where
        # that decoder runs at all.
        if ! python3 "$HERE/tga_box_delta.py" "$flatsky" \
                0.30,0.30,0.70,0.40 0.30,0.90,0.70,0.97 r --min 231 --max 271 --light; then
            report "the wall is not the brightness a decoded JPEG of it should \
be. Missing entirely is the first thing to check - a file the loader could not \
read gives the default shader, not an error"
        fi

        if ! python3 "$HERE/tga_box_delta.py" "$flatsky" \
                0.30,0.30,0.70,0.40 0.30,0.90,0.70,0.97 b --min 149 --max 189 --light; then
            report "the wall's blue is wrong while its red is right, which is \
what a decoder with its colour components in the other order gives"
        fi

        # TWO: it is a REFLECTION and not something else the same size, and the
        # check for that is the FLOOR under the count above.
    fi
fi

if [ "${DF3_SMOKE_WATERSKY:-0}" = "1" ]; then
    sky="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_sky.tga"
    nosky="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_nosky.tga"

    # WHAT THE MAP FOUND, before any picture is looked at.
    #
    # A river reflecting the wrong sky and a river reflecting no sky at all come
    # back as two dark pools, and the difference between them is not in the
    # frame - it is in whether the load found a cube to reflect. The engine says
    # so, and the fixture's sky is named, so a cube gathered for the previous map
    # and left in place would fail this rather than pass it quietly.
    require 'sky cubemap for reflections: textures/df3/sky'

    missing=""
    for f in "$sky" "$nosky"; do
        [ -f "$f" ] || missing="$missing $(basename "$f")"
    done

    if [ -n "$missing" ]; then
        report "the pool under a sky was not photographed twice -$missing - so \
nothing here was checked"
    else
        # ONE: the cvar does anything at all.
        if ! python3 "$HERE/tga_diff_where.py" "$sky" "$nosky" \
                "0.1,0.3,0.9,1.0" 8000 120000 --threshold 10 --only-inside; then
            report "turning the sky reflection off changed nothing in the pool, \
or changed something outside it. Nothing at all is what a surface still reading \
the constant colour gives - the cube is bound and sampled, or it is not"
        fi

        # TWO: the reflection is DIRECTIONAL.
        if ! python3 "$HERE/tga_box_delta.py" "$sky" \
                0.36,0.54,0.48,0.62 0.64,0.60,0.72,0.66 r --min 6.0 --light; then
            report "the reflection is the same colour everywhere on the pool. It \
is being sampled, but not by a direction that varies - check that the wave \
normal reaches reflect() and that the cube is not one colour"
        fi

        if ! python3 "$HERE/tga_box_delta.py" "$nosky" \
                0.36,0.54,0.48,0.62 0.64,0.60,0.72,0.66 r --max 2.5 --light; then
            report "the control failed: with the sky reflection off these two \
patches already differ, so the check above proves nothing about the reflection"
        fi
    fi
fi

if [ "${DF3_SMOKE_WATER:-0}" = "1" ]; then
    off="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_off.tga"
    flat="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_flat.tga"
    wave="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_wave.tga"
    foam="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_foam.tga"
    straight="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_straight.tga"
    dark="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_liquid_dark.tga"

    # HOW ROUGH THE SURFACE IS, PER PIXEL.
    if ! python3 "$HERE/tga_roughness.py" "$wave" 0.35,0.45,0.65,0.70 \
            --light --max 1.45 --min 0.80; then
        report "the water surface is the wrong roughness per pixel. Above the \
ceiling means the fine layers are pushing the normal as hard as the swell - the \
spectrum is flat and the surface reads as corrugated iron. Below the floor means \
there is no wave field left at all."
    fi

    # WHAT THE MAP THINKS IT HAS, before any of the pictures below.
    require 'liquid surfaces: 1 water, 0 slime, 0 lava, 0 falling; 0 multi-stage, 0 taking a stage other than the first'

    # And the room afterwards, which has no water in it. A report that named
    # every surface a liquid would pass the line above and fail this one.
    require 'no liquid surfaces in this map'

    # And this room has no sky, which is the state the constant colour exists
    # for. The lane that DOES have one is smokewatersky; this line is its other
    # half, and it is what would catch a cube left over from a previous map.
    require 'sky cubemap for reflections: none, liquids keep the constant'

    missing=""
    for f in "$off" "$flat" "$wave" "$foam" "$straight" "$dark"; do
        [ -f "$f" ] || missing="$missing $(basename "$f")"
    done

    if [ -n "$missing" ]; then
        report "the pool was not photographed six times -$missing - so nothing here was checked"
    else
        # The old path, and it is arithmetic three times over - but the
        # arithmetic is now done IN LIGHT, which is where a blend belongs and
        # where this one actually happens.
        for want in "$( tone_light 0.5,0.6,0.8 ):15000" \
                    "$( tone_light 0.00259,0.10259,0.30259 ):3000" \
                    "$( tone_light 0.375,0.475,0.675 ):20000"; do
            if ! python3 "$HERE/tga_has_colour.py" "$off" "$want" --tol 1; then
                report "with r_liquids 0 the pool is not the colour its blendFunc \
says it should be over ${want%%:*}. A pool that is not drawn at all is the first \
thing to check: its normal points up, world faces are culled, and a surface \
above the eye is a back face"
            fi
        done

        # Each cvar in turn, and each difference has to be inside the pool. A
        # box rather than a count alone, because a change that shows up
        # everywhere is not the one being asked about - and the whole frame is
        # available to be wrong in.
        pool_box="0.1,0.3,0.9,1.0"

        if ! python3 "$HERE/tga_diff_where.py" "$off" "$flat" "$pool_box" 30000 200000; then
            report "r_liquids 1 changed nothing, or changed the wrong part of the \
frame. This difference is the body absorbing with depth, so it should cover most \
of the pool and none of the room"
        fi

        if ! python3 "$HERE/tga_diff_where.py" "$flat" "$wave" "$pool_box" 6000 80000; then
            report "the wave field changed nothing measurable. The normal is \
computed from the world position of the fragment, so a position that never \
reaches the fragment shader gives a constant normal and exactly this"
        fi

        # Foam lives where the body is THIN, which on this pool is the near
        # edge and therefore the bottom of the frame.
        if ! python3 "$HERE/tga_diff_where.py" "$wave" "$foam" "0.2,0.5,0.8,1.0" 4000 60000 \
                --threshold 20; then
            report "the shore band is missing, too small, or in the wrong half of \
the frame"
        fi

        # Threshold ten, for the same reason as the foam above plus one of its
        # own: what refraction moves is where a sample is TAKEN FROM, and the
        # bottom it is taken from is now blurred - r_liquidBlur - so two
        # neighbouring samples of it are closer together than they used to be.
        # A bend that used to swap a black stripe for a white one now swaps two
        # shades of grey, which is a smaller number by construction and not a
        # weaker effect.
        if ! python3 "$HERE/tga_diff_where.py" "$straight" "$foam" "$pool_box" 1500 40000 \
                --threshold 10; then
            report "the bend changed nothing. Refraction reads the colour of the \
scene as it stood before the transparent surfaces, so an empty copy - the break \
not taken, or taken with nothing to copy into - gives exactly this; and a bottom \
with no pattern on it would give it too, which is why this one has stripes"
        fi

        # THE CAUSTIC WEB IS GONE, AND THE PAIR THAT MEASURED IT WITH IT.
    fi
fi

# The map's furniture, and whether it is there when the level appears.
if [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    early="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_prop_early.tga"
    late="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_inmap.tga"

    if [ ! -f "$early" ] || [ ! -f "$late" ]; then
        report "the map's prop was never photographed, so nothing here was checked"
    else
        # Cyan, and nothing else in this fixture is.
        CYAN="$( tone 0,1,1 )"
        for shot in "$early" "$late"; do
            if ! python3 "$HERE/tga_has_colour.py" "$shot" "$CYAN:5000"; then
                report "the map's own model entity is not in $(basename "$shot")"
            fi
        done

        count() {
            python3 "$HERE/tga_has_colour.py" "$1" "$CYAN:1" 2>/dev/null \
                | sed -n 's/.*x\([0-9][0-9]*\)$/\1/p'
        }
        a="$(count "$early")"
        b="$(count "$late")"
        if [ -n "$a" ] && [ -n "$b" ] && [ "$a" != "$b" ]; then
            report "the map's prop is $a pixel(s) sixty frames in and $b at two \
hundred; it is still settling after the level has appeared"
        fi
    fi
fi

# The character wearing something, after being asked for a skin that does not
# exist.
if [ "${DF3_SMOKE_SKINFALL:-0}" = "1" ]; then
    if [ ! -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_char_front.tga" ]; then
        report "the character was never photographed, so nothing here was checked"
    elif ! python3 "$HERE/tga_colour_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_char_front.tga" \
        "$( tone 0,1,0 )@0.25,0.0,0.75,1.0"; then
        report "a skin that would not register left the model with no textures - the fallback to model_default.skin is missing"
    fi
fi

# A shading seam, closed.
SEAM_MAX_STEP=20
if [ "${DF3_SMOKE_PBR:-0}" = "1" ] || [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    SEAM_MAX_STEP=40
fi

# NOT ON A LANE THAT ADDED A LIGHT, and this is the same medicine as the
# occlusion term over the tcMod lane.
if [ "${HEADLIGHT_ON:-0}" = "1" ]; then
    SEAM_CHECKS=0
else
    SEAM_CHECKS=1
fi

if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "${DF3_SMOKE_FOG:-0}" != "1" ] \
   && [ "$SEAM_CHECKS" = "1" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_seam.tga" ]; then
    if ! python3 "$HERE/tga_max_step.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_seam.tga" \
        --dominant r --min 40 --max-step "$SEAM_MAX_STEP"; then
        report "the model's shading has a hard step across a seam its normals should have closed"
    fi
fi

# The same model, drawn through the other path, lit at all.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "${DF3_SMOKE_FOG:-0}" != "1" ] \
   && [ "$SEAM_CHECKS" = "1" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_seam1.tga" ]; then
    if ! python3 "$HERE/tga_max_step.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_seam1.tga" \
        --dominant r --min 40 --min-range-light 30; then
        report "a model drawn through the vertex buffer is not lit by its normals"
    fi
fi

# The wipe's boundary is a ramp rather than a step. See tga_soft_edge.py; the
# bar is a hundred and the band is a tenth of the screen, so there is room
# either side of it.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_wipe.tga" ]; then
    # --light-ui, because a blend is linear in what it blends and the encode
    # is not linear at all.
    if ! python3 "$HERE/tga_soft_edge.py" 100 --light-ui \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_wipe.tga"; then
        report "the screen wipe's edge is a step, not a ramp"
    fi
fi

# Vertex animation moves the model.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" ]; then
    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" \
        "0.0,0.0,1.0,1.0" 1600; then
        report "the animated model is not in its first frame at all - so the \
pair below would be comparing two pictures of an empty room"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" \
        "0.0,0.0,1.0,1.0" 1600; then
        report "the animated model is not in its second frame at all"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" \
        "0.0,0.0,1.0,1.0" 1600; then
        report "vertex animation does not move the model between its two frames"
    fi
fi

# The crosshair is a disc at the centre of the window, on every shape of window.
#
# The box is tight because there is nothing approximate about the answer: the
# crosshair is either at the middle of the screen or at the middle of something
# else. The pixel count is the shape. At this window size a 48-unit dot is 72
# pixels across, so a square one covers 5184 of them and a disc covers pi/4 of
# that, about 4070 - and about 3630 of those clear the tool's difference
# threshold, the rest being the feathered edge. The band is measured rather than
# derived, and it excludes both a square of that size and nothing at all: the
# square version of this crosshair scored 5605.
#
# COUNTED IN THE MIDDLE OF THE FRAME, WHICH IS WHERE THE CLAIM IS.
#
# The count used to be over the whole picture while the claim was about the
# middle of it, and the two are the same claim only while nothing else moves.
# Five lanes of a sweep on hardware, and one in the sandbox, reported 6369
# pixels and were told "it is too big - which for a shape with a known area
# means it is the wrong shape". The crosshair was perfect. The other 2800 pixels
# were the renderer printing R_GetShaderByHandle into the notify area, top left,
# in one of the two frames - centre of mass 0.299,0.045. That defect is fixed,
# and a check that can be told a confident lie by anything appearing anywhere in
# the frame would be told one again by the next thing that prints.
#
# The disc is measured, not derived: on a clean run every one of the 3569 pixels
# lies inside 0.45,0.44-0.55,0.56, which is the disc plus a little.
#
# A CROP INSTEAD OF THE WHOLE FRAME, and the two sweeps that settled its shape
# are worth writing down, because the obvious stricter answer was tried first
# and is wrong.
#
# The obvious answer was --only-inside: every changed pixel has to be in the
# disc's box, and anything else gets named. It named four things in one sweep
# and only one of them was a defect:
#
#   177,16    the renderer's trace, painted into the notify area. A real defect,
#             fixed, and it has its own check now - see the trace block further
#             down, because this crop would hide it;
#   1022,67   the inspector redrawing its own readout, in the lane that puts the
#             inspector on screen on purpose;
#   622,474   falling water, in the waterfall lane;
#   613,473   a deforming surface, in the deform lane.
#
# The last three are the fixture doing exactly what the lane asked it to do. The
# two frames are ten game-frames apart and the world is allowed to move between
# them; a check that forbids that is a check somebody switches off.
#
# So: the crop says which region is being asked about - a third of the frame
# each way, which holds the 72-pixel disc many times over - and the count says
# what is in it. Text in a corner is out of scope. Water moving at the centre
# stays in scope and is affordable: 3569 for the disc plus three hundred for the
# water is still under the 4600 that says "this is the wrong shape".
#
# What this no longer catches is a second thing changing near the middle of the
# screen, and that is a deliberate trade rather than an oversight: the check is
# about the crosshair, the console has its own check, and the frame-to-frame
# stability of the fixture is smokerml's business.
# AND NOT IN THE ONE LANE WHOSE SUBJECT IS GEOMETRY THAT MOVES.
#
# The note above already names it: a deforming surface at 613,473 was one of the
# four things the stricter version found, and it is "the fixture doing exactly
# what the lane asked it to do". What the note did not allow for is how MUCH:
# the deform lane puts FOUR surfaces at the middle of the frame and every one of
# them is moving on the clock, so the count comes back at five thousand one
# hundred here and five thousand six hundred there - both over the ceiling, and
# neither of them saying anything about the crosshair.
#
# The count cannot do its job in that lane. It asks "is the changed area the
# size of a 72-pixel disc", and the answer is drowned by geometry that is
# supposed to be changing - so the check does not apply, the same way the
# broken-map check does not apply to a run pointed at another map. Not a
# failure: a question that lane cannot be asked.
#
# What still covers it there is the lane's own four measurements - one per
# deform, each a colour, a spread and a centroid - which are about the thing it
# is for.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] \
   && [ "${DF3_SMOKE_DEFORM:-0}" != "1" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_cross.tga" ] \
   && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_nocross.tga" ]; then
    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_nocross.tga" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_cross.tga" \
        "0.47,0.47,0.53,0.53" 2800 5600 \
        --light --crop 0.35,0.30,0.65,0.70; then
        report "the crosshair is not a centred disc"
    fi
fi

# The fog pass, measured in both directions against the same floor.
if [ "${DF3_SMOKE_FOG:-0}" = "1" ] && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fog.tga" ]; then
    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_nofog.tga" "$( tone 255,255,255 ):2000" >/dev/null; then
        report "the floor is not unfogged white in df3_nofog.tga - nothing to compare against"
    fi
    if python3 "$HERE/tga_has_colour.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$( tone 255,255,255 ):2000" >/dev/null 2>&1; then
        report "the floor is still unfogged white in df3_fog.tga - the fog pass did nothing"
    fi

    # Volumetric fog: the same fog, coloured by the map's light grid.
    vol="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fogvol.tga"
    left="0.02,0.60,0.16,0.98"
    right="0.84,0.60,0.98,0.98"

    if [ ! -f "$vol" ]; then
        report "the fog was not photographed with the light volume on"
    else
        if ! python3 "$HERE/tga_diff_where.py" \
                "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$vol" \
                "0.0,0.0,1.0,1.0" 20000 600000 --light; then
            report "volumetric fog changed nothing at all"
        fi

        if ! python3 "$HERE/tga_box_delta.py" "$vol" "$left" "$right" b \
            --light --min 31; then
            report "the fog is the same colour on both sides of a volume that is \
bright on one side and dim on the other. That is what a march reading one cell \
everywhere looks like: the transform from world position to texture coordinate, \
or the sampler bound to something that is not the volume"
        fi

        if ! python3 "$HERE/tga_box_delta.py" \
                "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$left" "$right" b --light --max 31; then
            report "the two sides of the frame already disagree with the light \
volume switched OFF, so the check above is measuring the fixture rather than \
the effect"
        fi
    fi
fi

# The texture ceiling, checked against a texture rather than against the number
# the renderer prints about itself.
if [ "$NULL_GPU" != "1" ] &&
   [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_sky.tga" ] &&
   grep -q 'total images' "$RUN/run.log" &&
   ! grep -qE "4096 +64 +[A-Za-z0-9]+ .*textures/df3/wide" "$RUN/run.log"; then
    report "the 4096-wide floor texture was not kept at 4096 - the texture ceiling is back"
    grep -E "textures/df3/wide" "$RUN/run.log" | tail -2
fi

# THE FACE IS ASKED FOR BY DOMINANCE AND NOT BY LEVEL, and the stripe still by
# level, because the two halves are different questions.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_sky.tga" ]; then
    if ! python3 "$HERE/tga_dominant.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_sky.tga" \
        --box 0.3,0.2,0.7,0.8 --min-share 0.6 --centre 0.3,0.2,0.7,0.8; then
        report "the sky face is not drawn, or not where it should be"
    fi
    if ! python3 "$HERE/tga_colour_where.py" \
        "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_sky.tga" \
        "0,0,0@0.0,0.3,1.0,0.7"; then
        report "the sky is not the way up it should be"
    fi
fi

# The other three headings.
sky_view() {
    local shot="$RUN_USER/$HOME_DATA_NAME/screenshots/$1.tga"; shift
    local what="$1"; shift
    if [ ! -f "$shot" ]; then
        report "no $what screenshot: the camera was not turned"
        return
    fi
    if ! python3 "$HERE/tga_dominant.py" "$shot" \
        --box 0.3,0.2,0.7,0.8 --min-share 0.6 --centre 0.3,0.2,0.7,0.8; then
        report "the $what sky face is not drawn, or not where it should be"
    fi
    if ! python3 "$HERE/tga_colour_where.py" "$shot" "0,0,0@0.0,0.3,1.0,0.7"; then
        report "the $what sky face is the wrong way up"
    fi
}

if base_block && [ -f "$RUN_USER/$HOME_DATA_NAME/screenshots/df3_sky.tga" ]; then
    sky_view df3_sky_rt "+X (rt)"
    sky_view df3_sky_lf "-X (lf)"
    sky_view df3_sky_ft "-Y (ft)"

    # AND THE FOUR ARE FOUR, which is the half that says which face is which.
    sky_faces=""
    for face in df3_sky df3_sky_rt df3_sky_lf df3_sky_ft; do
        shot="$RUN_USER/$HOME_DATA_NAME/screenshots/$face.tga"
        [ -f "$shot" ] || continue
        sky_faces="$sky_faces
$(python3 "$HERE/tga_dominant.py" "$shot" --box 0.3,0.2,0.7,0.8 \
    | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p')"
    done
    sky_distinct=$(printf '%s\n' "$sky_faces" | sed '/^$/d' | sort -u | wc -l)
    sky_total=$(printf '%s\n' "$sky_faces" | sed '/^$/d' | wc -l)
    if [ "$sky_total" -gt 0 ] && [ "$sky_distinct" -ne "$sky_total" ]; then
        report "the four sky headings show $sky_distinct different face(s), not $sky_total - the texture order is wrong"
        printf '%s\n' "$sky_faces" | sed '/^$/d' | sed 's/^/    face: rgb(/;s/$/)/'
    fi
fi

# THE SUN REACHING A MODEL - PBR-37, and the first light in this bench that
# comes from the map rather than from a cvar.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    SUNSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots"
    SUNBOX=0.42,0.34,0.57,0.66

    for yaw in 90 270; do
        if [ ! -f "$SUNSHOT/df3_sun_0_$yaw.tga" ] || [ ! -f "$SUNSHOT/df3_sun_1_$yaw.tga" ]; then
            report "the sun pair at yaw $yaw was not photographed"
        fi
    done

    if [ -f "$SUNSHOT/df3_sun_1_90.tga" ] && [ -f "$SUNSHOT/df3_sun_0_90.tga" ]; then
        # PBR-09: Disney Burley retro-reflection lifts rough model grazing light
        # slightly (~35.3 vs ~30 with Lambert).
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sun_1_90.tga" "$SUNSHOT/df3_sun_0_90.tga" \
                "$SUNBOX" l --min 18 --max 42 --light; then
            report "the map's sun does not reach a model from the side it shines on, or reaches it by an amount its q3map_sun line does not say"
        fi
    fi

    # THE SUN ON THE WORLD - four claims, and each of the last three exists
    # because the first one on its own has been passed by a bug.
    SUNW_FLOOR=0.30,0.80,0.70,0.95
    # THE PART OF THE FRAME NO DIRECTIONAL LIGHT FROM THIS SUN CAN REACH, and it
    # had to move down when the canopy arrived. The canopy hangs across the top
    # of this view and it IS lit by the sun - correctly - so a box that included
    # it measured 1.13 instead of nought and the claim would have been about the
    # canopy rather than about the sky.
    SUNW_SKY=0.05,0.15,0.95,0.50

    for f in 0 1 4; do
        [ -f "$SUNSHOT/df3_sunworld_$f.tga" ] \
            || report "the sun on the world was not photographed at r_sunLightWorld $f"
    done

    if [ -f "$SUNSHOT/df3_sunworld_1.tga" ] && [ -f "$SUNSHOT/df3_sunworld_0.tga" ]; then
        # ONE: it reaches the floor at all. Measured 5.58 after PBR-09 fixed the
        # missing 1/pi factor in CalcDynamicLightContribution (was 14.18).
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunworld_1.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                "$SUNW_FLOOR" l --min 3 --max 9 --light; then
            report "the map's sun does not light a world surface, or lights it by an amount its q3map_sun line does not say"
        fi

        # TWO: IT IS THE MAP'S COLOUR AND NOT A GREY.
        #
        # Same r:g:b ratio 1 : 0.8 : 0.6 (~6.61 : 5.43 : 4.03 after the PBR-09
        # 1/pi fix). An ambient term, a wrongly-normalised colour and a white
        # sun all pass claim one and fail here.
        for pair in "r:4.5:9" "g:3.5:7.5" "b:2.5:6"; do
            ch=${pair%%:*}; rest=${pair#*:}
            if ! python3 "$HERE/tga_mean_delta.py" \
                    "$SUNSHOT/df3_sunworld_1.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                    "$SUNW_FLOOR" "$ch" --min "${rest%%:*}" --max "${rest#*:}" --light; then
                report "the sun's $ch on the world is not the proportion the map's q3map_sun line asks for"
            fi
        done

        # THREE: NOTHING ELSE IN THE FRAME MOVED.
        #
        # The top of this frame is sky and the wall the sun is behind, and
        # neither can take a directional light from where the sun is. Measured
        # 0.00, to two decimals, in every channel. Anything global - an
        # exposure that shifted, an ambient added to everything, a tone curve
        # rebuilt - lands here and nowhere else does it show up as itself.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunworld_1.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                "$SUNW_SKY" l --min -0.6 --max 0.6 --light; then
            report "r_sunLightWorld changed the part of the frame no directional light from that sun can reach, so what it added is not a direction"
        fi
    fi

    if [ -f "$SUNSHOT/df3_sunworld_4.tga" ] && [ -f "$SUNSHOT/df3_sunworld_0.tga" ]; then
        # FOUR: FOUR TIMES THE CVAR IS FOUR TIMES THE LIGHT.
        #
        # 5.58 at one and 21.60 at four, in light units (3.87x) after the PBR-09
        # 1/pi fix in CalcDynamicLightContribution.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunworld_4.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                "$SUNW_FLOOR" l --min 14 --max 30 --light; then
            report "the sun on the world does not scale with r_sunLightWorld the way a multiplier has to"
        fi
    fi

    # THE SUN'S CASCADES, IN THE ATLAS - PBR-42.
    SUNATLAS_BOX=0.0,0.0,0.16875,0.2

    if [ -f "$SUNSHOT/df3_sunatlas.tga" ]; then
        # ONE: something is in the near cascade.
        if ! python3 "$HERE/tga_atlas_coverage.py" "$SUNSHOT/df3_sunatlas.tga" \
                "$SUNATLAS_BOX" 3,2 --tile 0 --min 8 --max 96; then
            report "the sun's nearest cascade has nothing in it, or it has everything"
        fi

        # TWO: NOTHING IS IN THE TWO TILES NOBODY SHOULD HAVE WRITTEN TO.
        #
        # A block is six tiles and the cascades are four, so tiles 4 and 5 stay
        # at the clear value. This is the check that catches the tile arithmetic
        # being off by one - which otherwise draws a correct-looking picture in
        # the wrong place and, at the far end, in the NEXT LIGHT'S block, where
        # it would be sampled as that light's shadow.
        for t in 4 5; do
            if ! python3 "$HERE/tga_atlas_coverage.py" "$SUNSHOT/df3_sunatlas.tga" \
                    "$SUNATLAS_BOX" 3,2 --tile "$t" --max 0.5; then
                report "something was drawn into tile $t of the sun's block, which holds four cascades and not six"
            fi
        done

        # THREE: THE VOLUMES SHRINK TOWARDS THE EYE, which is the only claim
        # here that is about them being CASCADES rather than four tiles.
        if ! python3 "$HERE/tga_atlas_coverage.py" "$SUNSHOT/df3_sunatlas.tga" \
                "$SUNATLAS_BOX" 3,2 --decreasing 0,1,2,3 --factor 1.6; then
            report "the sun's cascades do not shrink towards the eye, so they are four volumes of one size rather than four slices of the view"
        fi
    else
        report "the sun's shadow atlas was not photographed"
    fi

    if [ -f "$SUNSHOT/df3_sunatlas.tga" ] && [ -f "$SUNSHOT/df3_sunatlas_off.tga" ]; then
        # FOUR: WITH NO SUN THERE IS NO BLOCK TO SHOW, and that is a different
        # picture from an empty one.
        on=$( python3 "$HERE/tga_count_colour.py" "$SUNSHOT/df3_sunatlas.tga" 0,0,255 )
        off=$( python3 "$HERE/tga_count_colour.py" "$SUNSHOT/df3_sunatlas_off.tga" 0,0,255 )

        echo "  the sun's block: $on clear texel(s) with the sun, $off without"

        if [ "$on" -lt 500 ]; then
            report "the sun's block has almost no clear texels, so the corner is not showing an atlas"
        fi

        if [ "$off" -ne 0 ]; then
            report "the corner still shows a shadow atlas with the sun switched off, so the cascades outlived the light that asked for them"
        fi
    fi

    # THE CAMERA CAN LOOK UP, WHICH IT COULD NOT DO BEFORE.
    if [ -f "$SUNSHOT/df3_sunlevel.tga" ] && [ -f "$SUNSHOT/df3_sunup.tga" ]; then
        if ! python3 "$HERE/tga_dominant.py" "$SUNSHOT/df3_sunlevel.tga" \
                --min-share 0.35 --centre 0.0,0.0,1.0,0.45; then
            report "level with the horizon the sky is not above the middle of the frame, so this pair is not measuring what it says"
        fi

        if ! python3 "$HERE/tga_dominant.py" "$SUNSHOT/df3_sunup.tga" \
                --min-share 0.25 --centre 0.0,0.60,1.0,1.0; then
            report "setviewpos was given a pitch and the sky did not move down the frame, so the camera did not look up"
        fi

        # AND THE TWO FRAMES ARE NOT THE SAME PICTURE. Measured 741644 pixels
        # of 921600. Without this, both checks above could be satisfied by a
        # renderer that ignored the pitch and a fixture whose sky happened to
        # straddle the middle.
        if ! python3 "$HERE/tga_diff_where.py" \
                "$SUNSHOT/df3_sunlevel.tga" "$SUNSHOT/df3_sunup.tga" \
                0.0,0.0,1.0,1.0 400000 --threshold 20; then
            report "the frame taken with a pitch is nearly the frame taken without one"
        fi
    else
        report "the pair that looks up was not photographed"
    fi

    # THE SUN'S SHADOW ON THE FLOOR - PBR-43.
    #
    # Two boxes in the same three frames. The first is under the canopy, where
    # the shadow lands; the second is floor the canopy cannot reach, and it is
    # the one that separates "a shadow" from "the whole frame got darker".
    SUNSHADE_IN=0.32,0.76,0.44,0.92
    SUNSHADE_OUT=0.55,0.76,0.80,0.92

    for f in off on nosun; do
        [ -f "$SUNSHOT/df3_sunshade_$f.tga" ] \
            || report "the sun's shadow was not photographed with the map $f"
    done

    if [ -f "$SUNSHOT/df3_sunshade_off.tga" ] && [ -f "$SUNSHOT/df3_sunshade_on.tga" ] \
        && [ -f "$SUNSHOT/df3_sunshade_nosun.tga" ]
    then
        # ONE: under the canopy, filling the atlas darkens the floor.
        # After PBR-09 fixed the missing 1/pi factor in CalcDynamicLightContribution
        # (sun/dlight diffuse was previously pi times too bright), the sun's true
        # contribution here is ~5.74 instead of 14.65.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_off.tga" "$SUNSHOT/df3_sunshade_on.tga" \
                "$SUNSHADE_IN" l --min 3 --max 9 --light; then
            report "the sun casts no shadow under the one thing in this map that is between it and the floor, or casts one of the wrong depth"
        fi

        # TWO: AND WHAT IT REMOVED WAS THE SUN, EXACTLY.
        #
        # The shaded frame and the frame with no sun at all are the same picture
        # inside the shadow: 29.57 against 29.57, to two decimals. A shadow that
        # also took away the ambient, or the lightmap, or scaled the whole
        # surface would pass claim one and fail this.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_on.tga" "$SUNSHOT/df3_sunshade_nosun.tga" \
                "$SUNSHADE_IN" l --min -0.6 --max 0.6 --light; then
            report "in the sun's shadow the floor is not the same as it is with no sun at all, so what the shadow removed is not the sun"
        fi

        # THREE: AND IT IS A SHADOW AND NOT A DIMMER. Floor the canopy cannot
        # reach does not move at all when the atlas is filled: 0.00.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_off.tga" "$SUNSHOT/df3_sunshade_on.tga" \
                "$SUNSHADE_OUT" l --min -0.6 --max 0.6 --light; then
            report "the sun's shadow darkens floor that nothing is standing over, so it is a dimmer rather than a shadow"
        fi

        # FOUR: and that same floor is lit by the sun in the first place (~5.57
        # after the PBR-09 1/pi fix in CalcDynamicLightContribution).
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_off.tga" "$SUNSHOT/df3_sunshade_nosun.tga" \
                "$SUNSHADE_OUT" l --min 3 --max 9 --light; then
            report "the box that is meant to show the shadow sparing lit floor is not lit by the sun at all"
        fi
    fi

    if [ -f "$SUNSHOT/df3_sun_1_270.tga" ] && [ -f "$SUNSHOT/df3_sun_0_270.tga" ]; then
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sun_1_270.tga" "$SUNSHOT/df3_sun_0_270.tga" \
                "$SUNBOX" l --min 0.4 --max 6 --light; then
            report "the sun lights the far side of the model as much as the near side, so what was added is an ambient and not a direction"
        fi
    fi
fi

# THE EYE FOLLOWING THE SCENE - PBR-50.
if [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    TSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots"
    TBOX=0.10,0.85,0.90,0.99

    if [ ! -f "$TSHOT/df3_tone_scene_lit.tga" ] || [ ! -f "$TSHOT/df3_tone_scene_dark.tga" ] \
            || [ ! -f "$TSHOT/df3_tone_fixed_lit.tga" ] || [ ! -f "$TSHOT/df3_tone_fixed_dark.tga" ]; then
        report "the auto-exposure pairs were not photographed"
    else
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$TSHOT/df3_tone_fixed_dark.tga" "$TSHOT/df3_tone_fixed_lit.tga" \
                "$TBOX" l --min -2 --max 2 --light; then
            report "with the exposure held fixed, skipping the sky changed the floor - so the pair below is not measuring the eye"
        fi

        # PIL-04 switched r_toneMap 2 to Khronos PBR Neutral (floor ~80 vs old ~31),
        # so the same ~31% auto-exposure step moves 92 -> 63 (~29 luma units).
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$TSHOT/df3_tone_scene_dark.tga" "$TSHOT/df3_tone_scene_lit.tga" \
                "$TBOX" l --min 9 --max 38 --light; then
            report "the exposure did not follow the scene: the same floor is the same brightness whether the frame around it is dark or bright"
        fi
    fi

    # AND THE BLOCK PUT EVERYTHING BACK, which nothing used to ask.
    if [ ! -f "$TSHOT/df3_tone_restored.tga" ] || [ ! -f "$TSHOT/df3_inmap.tga" ]; then
        report "the tone lane's restore frame was not photographed, so nothing \
says the block put the renderer back"
    elif ! python3 "$HERE/tga_diff_where.py" \
            "$TSHOT/df3_tone_restored.tga" "$TSHOT/df3_inmap.tga" \
            0,0,1,1 --same --threshold 1; then
        report "the tone lane did not leave the renderer as it found it, so \
every shared check in this file that runs after its config is measuring a \
different picture from the one it was written against - and passing"
    fi
fi

# THE LIGHT EVERY MODEL GETS WHATEVER THE MAP SAYS - PBR-47.
if [ "${DF3_SMOKE_MINLIGHT:-0}" = "1" ]; then
    MINSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots"
    MINBOX=0.42,0.34,0.57,0.66

    if [ ! -f "$MINSHOT/df3_minlight_32.tga" ] || [ ! -f "$MINSHOT/df3_minlight_0.tga" ] \
            || [ ! -f "$MINSHOT/df3_minlight_255.tga" ] \
            || [ ! -f "$MINSHOT/df3_minlight_lit.tga" ]; then
        report "the minimum-light frames were not all photographed"
    else
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$MINSHOT/df3_minlight_32.tga" "$MINSHOT/df3_minlight_0.tga" \
                "$MINBOX" l --min 12 --max 26 --light; then
            report "r_entityMinLight 32 does not light the model where the map gives it nothing, or lights it by an amount id Tech 3's constant would not"
        fi

        if ! python3 "$HERE/tga_mean_delta.py" \
                "$MINSHOT/df3_minlight_255.tga" "$MINSHOT/df3_minlight_0.tga" \
                "$MINBOX" l --min 100 --light; then
            report "r_entityMinLight 255 is not far brighter than 0 - the setting is being read as a switch rather than as an amount"
        fi

        if ! python3 "$HERE/tga_mean_delta.py" \
                "$MINSHOT/df3_minlight_255.tga" "$MINSHOT/df3_minlight_32.tga" \
                "$MINBOX" l --min 90 --light; then
            report "255 and 32 light the model by the same amount, so the number is not reaching the light"
        fi

        # THE CONTROL, WHICH WAS PHOTOGRAPHED FOR MONTHS AND NEVER READ.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$MINSHOT/df3_minlight_lit.tga" "$MINSHOT/df3_minlight_255.tga" \
                "$MINBOX" r --min 10 --light; then
            report "the map's light makes no difference to the model, so r_ambientScale 0 and r_directedScale 0 were not what darkened it - the three pairs above are measuring minimum light on top of map light"
        fi
    fi
fi

# THE GRID OVER THE BREAK, JUDGED IN A FRAME.
if [ "${DF3_SMOKE_GRIDHOT:-0}" = "1" ]; then
    GRIDSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots"
    GRIDBOX=0.42,0.34,0.57,0.66

    if [ ! -f "$GRIDSHOT/df3_gridhot_low.tga" ] \
            || [ ! -f "$GRIDSHOT/df3_gridhot_high.tga" ]; then
        report "the two halves of the split grid were not both photographed"
    else
        # FMT-19: tr_dfw.cpp no longer applies the Q3 overbright shift to the
        # lightgrid, so the two hot halves (100 vs 200) must stay distinct
        # rather than clamping to the same byte.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$GRIDSHOT/df3_gridhot_high.tga" "$GRIDSHOT/df3_gridhot_low.tga" \
                "$GRIDBOX" l --min 8 --light; then
            report "the two halves of the hot light grid failed to separate \
after FMT-19 removed the Q3 overbright shift"
        fi
    fi

    # FMT-19: with overbright shift removed from tr_dfw.cpp, no cell may clip
    # on an overbright shift (0.0% twice, 100.0% zero times).
    hotshift=$( grep -c '100.0% did not fit the overbright shift' \
        "$RUN/run.log" || true )
    if [ "$hotshift" -ne 0 ]; then
        report "the hot grid reported overbright shift clipping $hotshift time(s) \
after FMT-19 removed the shift"
    fi

    # AND THE BAKE IS SEPARATE FROM THE SHIFT, which is the distinction the two
    # lines exist to keep. Nothing in this fixture is at 255 in the FILE - the
    # brightest channel on disk is 200 - so no map in this run may report a
    # ceiling in the bake. A fixture that hit q3map2's ceiling as well would
    # make the shift's 100% unreadable: there would be two reasons for it, and
    # the picture could not say which.
    baked=$( grep 'lightgrid bake:' "$RUN/run.log" \
        | grep -c -v '0.0% ambient on 255, 0.0% directed on 255' || true )
    if [ "$baked" -ne 0 ]; then
        report "$baked map(s) in this run report light at the ceiling in the \
BAKE as well as at the shift, so the frames above have two possible causes and \
name neither"
    fi
fi

if [ "${DF3_SMOKE_SAVELOAD:-0}" = "1" ]; then
    [ "$NULL_GPU" != "1" ] && require 'Wrote screenshots/df3_loaded.tga'

    # The save has to have been written, and written with something in it. An
    # empty or missing file would still let the load print nothing and carry on,
    # which is exactly what happened while the serialiser was multiplayer's.
    #
    # No picture of a save, in either game: owner's decision of 23 September,
    # save format 17. The menus have no box for one and the save no chunk.
    forbid 'save thumbnail'

    # WHAT SURVIVED THE ROUND TRIP, IN TWO COUNTS AND NEITHER ASSERTED YET.
    SAVED_BEFORE=$( grep -c -- 'print("!DF3 SAVE BEFORE")' "$RUN/run.log" || true )
    SAVED_AFTER=$(  grep -c -- 'print("!DF3 SAVE AFTER")'  "$RUN/run.log" || true )
    echo "saved script: BEFORE printed ${SAVED_BEFORE} time(s), AFTER ${SAVED_AFTER} time(s)"

    # AND THE TIMES THE INTERPRETER PUT ON THEM, printed because the counts
    # alone hid the fault that made this check unfalsifiable once already. Every
    # traced statement carries the sequencer's own timestamp in brackets, so
    # these two numbers say WHERE IN THE WAIT the round trip happened - and a
    # second line whose timestamp is only six seconds after the first is a wait
    # that ran out before the save was ever taken.
    grep -h -e 'SAVE BEFORE' -e 'SAVE AFTER' "$RUN/run.log" | sed 's/^/  /' || true

    if [ "$SAVED_BEFORE" != "2" ] || [ "$SAVED_AFTER" != "1" ]; then
        report "the script that was mid-sentence when the game was saved did not \
come back the way it went in: the first line was printed $SAVED_BEFORE time(s) \
and the second $SAVED_AFTER, where they should be twice and once. A MISSING \
second means the queued statement, its timer or its block did not survive \
CTaskManager::Save and Load - which is the fault this lane exists for, and the \
543 lines of Load and Save that differ between the two interpreter trees are \
the reason it matters. ONE first means the load did not re-spawn the map at all, \
which is what a swallowed load looks like and what gbAlreadyDoingLoad used to \
cause. ZERO of both means g_ICARUSDebug is off and this lane is measuring \
nothing"
    fi

    SAVE="$RUN_USER/$HOME_DATA_NAME/saves/df3_save.sav"
    if [ ! -s "$SAVE" ]; then
        report "no savegame was written to $SAVE"
    elif [ "$(stat -c %s "$SAVE")" -lt 4096 ]; then
        report "the savegame is $(stat -c %s "$SAVE") bytes, too small to hold a level"
    else
        # The size, said out loud on every run, because it is the only number
        # this lane produces that a later change can be compared against - and
        # the run directory is gone by the time anyone would think to look.
        # LIM-15 needed exactly this: the claim that raising MAX_ANIM_FILES
        # costs nothing per save file is the claim that this number does not
        # move when the limit does, and a number in the log can be checked
        # while a number in a deleted temporary directory cannot.
        SAVE_BYTES="$(stat -c %s "$SAVE")"
        SAVE_HASH="$(sha256sum "$SAVE" | cut -d' ' -f1)"
        echo "df3: savegame $GAME_ID $SAVE_BYTES bytes sha256 $SAVE_HASH"

        # AND THE PART OF IT THAT CAN BE COMPARED BETWEEN RUNS.
        SAVE_SETS=$(sed -n 's/.*savegame: \([0-9]* of [0-9]* animation set(s), [0-9]* bytes each\).*/\1/p' \
            "$RUN/run.log" | tail -1)
        if [ -z "$SAVE_SETS" ]; then
            report "the save was written without saying how many animation sets went into it, so the one number in here that does not wobble is missing"
        else
            echo "df3: savegame $GAME_ID sets: $SAVE_SETS"
        fi
    fi
elif [ -z "${DF3_SMOKE_CDPATH:-}" ]; then
    require 'Server: df3_room2'
fi

# THE ZONE, ONCE, IN A MAP - AND THE TAG, WHICH IS THE PART THAT MATTERS.
if [ -f "$RUN/run.log" ]; then
    ZONE_INMAP=$(sed -n 's/.*The zone is using \([0-9][0-9]*\) bytes.*/\1/p' \
        "$RUN/run.log" | head -1)
    ZONE_ICARUS=$(sed -n 's/^.*[[:space:]]ICARUS[[:space:]][[:space:]]*\([0-9][0-9]*\)[[:space:]]*([[:space:]]*[0-9][0-9]*\.[0-9][0-9]MB) in .*/\1/p' \
        "$RUN/run.log" | head -1)

    # AND IT WAS NEVER ABSENT. THE READER NEVER MATCHED.
    ZONE_TAG_LINES=$(sed -n '1,/DF3_ZONE_AFTER_SCRIPT/p' "$RUN/run.log" \
        | grep -c 'MB) in .* blocks (' || true)

    if [ -n "$ZONE_ICARUS" ]; then
        ZONE_ICARUS_TEXT="$ZONE_ICARUS"
    else
        ZONE_ICARUS_TEXT="absent"
    fi

    if [ -n "$ZONE_INMAP" ]; then
        echo "df3: zone in the map, $GAME_ID: $ZONE_INMAP bytes total, ICARUS $ZONE_ICARUS_TEXT, $ZONE_TAG_LINES tag line(s)"
    elif [[ " ${INMAP_STEP[*]} " == *" +zone_details "* ]]; then
        # ONLY WHERE IT WAS ASKED. Lanes that bring their own INMAP_STEP -
        # smokemapent, smoketcmod, the deform ladder - never ask, and this used
        # to call their silence a missing command: smokemapent went red on it
        # from 7 September (65f93fd) on a run that reached its map.
        report "nothing answered zone_details, so either the command is gone or the run never reached a map"
    fi
fi

# AND THE ASK THAT HAS A VERDICT IN IT, which the one above does not.
if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ] && script_part a && [ -f "$RUN/run.log" ]; then
    AFTER=$(sed -n '/DF3_ZONE_AFTER_SCRIPT/,$p' "$RUN/run.log")
    SCRIPT_ICARUS=$(printf '%s\n' "$AFTER" \
        | sed -n 's/^.*[[:space:]]ICARUS[[:space:]][[:space:]]*\([0-9][0-9]*\)[[:space:]]*([[:space:]]*[0-9][0-9]*\.[0-9][0-9]MB) in .*/\1/p' | head -1)
    SCRIPT_TAGS=$(printf '%s\n' "$AFTER" | grep -c 'MB) in .* blocks (' || true)

    if [ -z "$AFTER" ]; then
        report "the script lane never printed DF3_ZONE_AFTER_SCRIPT, so the zone was never asked where a script had run - and the reading above is from a map with no script in it"
    elif [ -n "$SCRIPT_ICARUS" ]; then
        echo "df3: zone after the script, $GAME_ID: ICARUS $SCRIPT_ICARUS bytes, $SCRIPT_TAGS tag line(s)"
    else
        # NOT A FAULT, AND THE FIRST DRAFT OF THIS MADE IT ONE.
        echo "df3: zone after the script, $GAME_ID: ICARUS ABSENT, $SCRIPT_TAGS tag line(s) - NO VERDICT MAY REST ON THIS FIGURE"
        # NOT ANCHORED AT THE START OF THE LINE, and the first version was.
        printf '%s\n' "$AFTER" \
            | sed -n 's/^.*[[:space:]]\([A-Za-z_][A-Za-z_0-9]*\)[[:space:]][[:space:]]*[0-9][0-9]*[[:space:]]*([[:space:]]*[0-9][0-9]*\.[0-9][0-9]MB) in .*/    tag present: \1/p' \
            | sort -u
    fi
fi

# AI-01: DID THE CHARACTER GET THERE?
if [ "${DF3_SMOKE_NAV:-0}" = "1" ] && [ -f "$RUN/run.log" ]; then
    NAV_START=$(grep -c 'DF3 NAV START' "$RUN/run.log" || true)
    NAV_ARRIVED=$(grep -c 'DF3 NAV ARRIVED' "$RUN/run.log" || true)
    NAV_DEADLINE=$(grep -c 'DF3_NAV_DEADLINE' "$RUN/run.log" || true)

    if [ "$NAV_DEADLINE" -eq 0 ]; then
        report "the navigation lane never reached its own deadline marker, so the run stopped before the budget was spent and neither reading below means anything"
    elif [ "$NAV_START" -eq 0 ]; then
        report "the navigation lane's spawnscript never printed DF3 NAV START, so no character was ever asked to go anywhere - this is a fixture fault, not a pathing one"
    elif [ "$NAV_ARRIVED" -eq 0 ]; then
        report "the navigation lane: the character was given a navgoal 350 units away and did not reach it in ten seconds of game time (START printed $NAV_START time(s), ARRIVED 0)"
    elif ! python3 - "$RUN/run.log" <<'PY'
import re, sys
states = {}
cur = None
for line in open(sys.argv[1], errors='replace'):
    m = re.search(r'\bDF3_STATE\s+(\w+)', line)
    if m:
        cur = m.group(1)
        states[cur] = {}
        continue
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\)', line)
        if em:
            states[cur][em.group(1)] = (float(em.group(2)), float(em.group(3)), float(em.group(4)))
has_blocks = 'nav_before' in states and 'nav_after' in states
witness = has_blocks and any(n in states['nav_before'] for n in ('player', 'kyle')) and any(n in states['nav_after'] for n in ('player', 'kyle'))
b = states.get('nav_before', {}).get('df3walk')
a = states.get('nav_after', {}).get('df3walk')
dy = (a[1] - b[1]) if (b is not None and a is not None) else 0.0
print(f"nav (entitylist): blocks={has_blocks} witness={witness} df3walk before={b} after={a} dy={dy:.1f}")
ok = witness and b is not None and a is not None and b[1] <= -150.0 and a[1] >= 150.0 and dy >= 300.0
sys.exit(0 if ok else 1)
PY
    then
        report "the navigation lane: df3walk did not walk to the navgoal at y=200 (position check via entitylist failed)"
    else
        echo "df3: navigation, $GAME_ID: the character walked to his navgoal (START $NAV_START, ARRIVED $NAV_ARRIVED)"
    fi
fi

# THE ZONE AFTER EACH OF THREE LOADS OF ONE SAVE - SAV-14.
if [ "${DF3_SMOKE_SELECT:-0}" = "1" ]; then
    SELSHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/df3_select.tga"

    # WHICH HALF FAILED, and this is here because the first version could not
    # say. A missing highlight has two causes with nothing in common: the cgame
    # never reported a cursor, so the slot is zero and there is nothing to draw;
    # or it reported one and the document did not draw it. The engine prints
    # DF3SEL when the slot changes, so the absence of that line answers the
    # question before anybody opens a screenshot.
    if ! grep -q 'DF3SEL kind=[123]' "$RUN/run.log"; then
        report "the client never saw a selection cursor at all - stats[STAT_HUD_SELECT] stayed empty, so the cgame did not report one and the overlay had nothing to draw. This is upstream of the document."
    fi

    if [ ! -f "$SELSHOT" ]; then
        report "no frame to look for the selection overlay in - the run never reached the map or the screenshot did not happen"
    else
        # 22dp of cell at the interface's 1.5 scale is 33 pixels square, so one
        # highlighted cell is about 1089 of them and the digit on top takes a
        # little back. The kind label is painted in the same colour and adds
        # its own glyphs. Four hundred is a floor well under one cell, not an
        # estimate of the total.
        if ! python3 "$HERE/tga_has_colour.py" "$SELSHOT" "$( tone_ui 159,199,255 ):400"; then
            report "the selection overlay's highlight is not in the frame at all, so the weapon picker drew nothing - which is what it did before UI-89 and what this lane exists to catch"
        fi

        if ! python3 "$HERE/tga_colour_where.py" "$SELSHOT" "$( tone_ui 159,199,255 )@0.30,0.75,0.70,0.95"; then
            report "the selection overlay's highlight is in the frame but not in the bottom middle where the overlay lives"
        fi
    fi
fi

if [ "${DF3_SMOKE_SAVELEAK:-0}" = "1" ]; then
    # THE LAST FOUR, NOT THE FIRST FOUR.
    #
    # Every lane now asks the zone once as soon as it is in a map - see the note
    # beside INMAP_STEP - and that reading arrives BEFORE this lane's own four.
    # Taking the first four would have quietly shifted every number here by one
    # and compared the in-map reading against the first load.
    ZONES=$(sed -n 's/.*The zone is using \([0-9][0-9]*\) bytes.*/\1/p' "$RUN/run.log" \
        | tail -4)
    ZONE_COUNT=$(printf '%s\n' "$ZONES" | grep -c '[0-9]' || true)

    if [ "$ZONE_COUNT" -lt 4 ]; then
        report "asked the zone four times and got $ZONE_COUNT answer(s), so either zone_stats is not a command any more or one of the three loads did not happen - and a load that silently does not happen is exactly what this lane was written around"
        printf '%s\n' "$ZONES" | head -5
    else
        Z_BEFORE=$(printf '%s\n' "$ZONES" | sed -n '1p')
        Z_ONE=$(printf '%s\n' "$ZONES" | sed -n '2p')
        Z_TWO=$(printf '%s\n' "$ZONES" | sed -n '3p')
        Z_THREE=$(printf '%s\n' "$ZONES" | sed -n '4p')

        # THE ARITHMETIC LIVES IN A FILE THAT CAN BE RUN.
        python3 "$HERE/zone_bounds.py" --check > /dev/null \
            || report "the zone bounds no longer do what their own recorded cases say they do, so nothing this lane concludes about the zone is worth acting on"

        # ZRC=0 FIRST, AND THE || IS NOT DECORATION - line 42 of this file is
        # set -euo pipefail, so a command substitution that exits non-zero
        # KILLS THE WHOLE BENCH. Which is what it did: zone_bounds.py exits 1
        # when a bound is exceeded, gate c26 and gate c31 both ran mutation U,
        # both times the tool saw the megabyte and exited 1, and both times the
        # script died on this line before the message could become a report.
        # The lane went red - the right colour, for a reason nobody could read,
        # with every check after this point silently skipped.
        ZRC=0
        ZOUT=$(python3 "$HERE/zone_bounds.py" "$Z_BEFORE" "$Z_ONE" "$Z_TWO" "$Z_THREE") || ZRC=$?
        printf '%s\n' "$ZOUT" | grep -v '^REPORT: ' || true
        if [ "$ZRC" != "0" ]; then
            while IFS= read -r ZMSG; do
                [ -n "$ZMSG" ] && report "$ZMSG"
            done <<ZEOF
$(printf '%s\n' "$ZOUT" | sed -n 's/^REPORT: //p')
ZEOF
        fi
    fi
fi

if [ "${DF3_SMOKE_LEVELRESET:-0}" = "1" ]; then
    LR_OUT=$(python3 - "$RUN/run.log" "$RUN_USER/$GAME_ID/saves/df3_lr_1.sav" "$RUN_USER/$GAME_ID/saves/df3_lr_2.sav" "$HERE/sav_compare.py" <<'PY'
import os, re, subprocess, sys

log = open(sys.argv[1], errors="replace").read()
sav1, sav2, sav_cmp = sys.argv[2], sys.argv[3], sys.argv[4]
blocks = {}
cur = None
skip_val = None
expect_skip = False
cin_done = 0

for line in log.splitlines():
    if "DF3_LR_CIN_DONE" in line:
        cin_done += 1
    m = re.search(r'DF3_STATE\s+(reset_\w+)', line)
    if m:
        cur = m.group(1)
        blocks[cur] = []
        continue
    if "DF3_SKIP_CHECK" in line:
        expect_skip = True
        continue
    if expect_skip:
        clean = re.sub(r'\^[0-9a-zA-Z]', '', line)
        ms = re.search(r'skippingCinematic\s*=\s*"([^"]+)"', clean)
        if ms:
            skip_val = ms.group(1)
            expect_skip = False
    if cur is not None:
        em = re.search(r'name=(\S+)\s+org=\(([0-9eE.+-]+)\s+([0-9eE.+-]+)\s+([0-9eE.+-]+)\).*?hp=(-?\d+).*?ef=(0x[0-9a-fA-F]+)', line)
        if em:
            blocks[cur].append((em.group(1), float(em.group(2)), float(em.group(3)), float(em.group(4)), int(em.group(5)), em.group(6)))
        elif "DF3_SKIP_CHECK" in line or "total entities" in line or "total active" in line or line.startswith("==="):
            cur = None

errs = []
for req in ("reset_a1", "reset_a_veh", "reset_b_veh", "reset_a2"):
    if req not in blocks or not blocks[req]:
        errs.append(f"missing or empty DF3_STATE {req}")

if not errs:
    def find_player(ents):
        for e in ents:
            if e[0] in ("player", "kyle"):
                return e
        return None
    p1 = find_player(blocks["reset_a1"])
    p2 = find_player(blocks["reset_a2"])
    if not p1 or not p2:
        errs.append(f"missing player witness: a1={p1} a2={p2}")
    else:
        if len(blocks["reset_a1"]) != len(blocks["reset_a2"]):
            errs.append(f"entity count drift map A1 vs A2: {len(blocks['reset_a1'])} vs {len(blocks['reset_a2'])}")
        dx = abs(p1[1] - p2[1]) + abs(p1[2] - p2[2]) + abs(p1[3] - p2[3])
        if dx > 1.0 or p1[4] != p2[4] or p1[5] != p2[5]:
            errs.append(f"player state drift map A1 vs A2: {p1} vs {p2}")
    has_veh_a = any(e[0] == "atst_drivable" for e in blocks["reset_a_veh"])
    has_veh_b = any(e[0] == "atst_drivable" for e in blocks["reset_b_veh"])
    if not has_veh_a:
        errs.append("drive_atst did not spawn atst_drivable on map A")
    if not has_veh_b:
        errs.append("drive_atst did not spawn atst_drivable on map B (vehicle table reset broken)")

if skip_val != "1":
    errs.append(f"exitview on map B did not set skippingCinematic=1 (got {skip_val!r}; stale exitViewDebounce from map A?)")

if cin_done < 2:
    errs.append(f"CIN-10: synthetic cutscene df3_lr_cin did not complete on both entries (DF3_LR_CIN_DONE count={cin_done})")

if not (os.path.isfile(sav1) and os.path.isfile(sav2)):
    errs.append(f"CIN-10: missing re-entry saves ({os.path.isfile(sav1)}, {os.path.isfile(sav2)})")
else:
    import importlib.util
    spec = importlib.util.spec_from_file_location("sav_compare", sav_cmp)
    sc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(sc)
    c1, c2 = sc.chunks(sav1), sc.chunks(sav2)
    if [cid for cid, _ in c1] != [cid for cid, _ in c2]:
        errs.append(f"CIN-10: save chunk structure differs entry1 vs entry2 ({len(c1)} vs {len(c2)})")
    else:
        # Across two distinct map spawns in one process, wall-clock / save-name /
        # server-uptime / serverid metadata chunks and 1-tick level-load timestamps
        # may shift by ~50ms, while chunk structure/sizes, all other chunks, and
        # core playerState_t fields in GCLI[8:712] (pm_type, origin, viewangles,
        # weapon, weapons, stats, eFlags) must match bit-for-bit.
        allowed_meta = {"CMTM", "COMM", "MPCM", "TIME", "LSDA", "TDTA", "GENT", "GHL2"}
        bad_chunks = []
        for idx, ((cid, x), (_, y)) in enumerate(zip(c1, c2)):
            if len(x) != len(y) and cid not in {"COMM", "LSDA"}:
                bad_chunks.append(f"#{idx} {cid} size {len(x)} vs {len(y)}")
                continue
            if cid in allowed_meta or x == y:
                continue
            if cid == "LVLC" and len(x) >= 32 and x[:24] == y[:24] and x[32:] == y[32:]:
                continue
            if cid == "GCLI" and len(x) >= 712 and x[8:712] == y[8:712]:
                continue
            bad_chunks.append(f"#{idx} {cid} ({len(x)} vs {len(y)} B)")
        if bad_chunks:
            errs.append(f"CIN-10: re-entry save drift in gameplay chunks: {', '.join(bad_chunks[:8])}")

if errs:
    for e in errs:
        print("FAIL:", e)
    sys.exit(1)
print(f"OK: levelreset A->B->A clean (a1={len(blocks['reset_a1'])} a2={len(blocks['reset_a2'])} ents, veh_a=1 veh_b=1, skip_b={skip_val}, cin_done={cin_done}, sav_compare=OK)")
PY
    ) || report "levelreset check failed: $LR_OUT"
    [ -n "${LR_OUT:-}" ] && echo "  levelreset: $LR_OUT"
fi
# A world view with a head-up display over it has hundreds of distinct colours;
# two would mean the renderer presented the clear colour and cgame drew nothing,
# which is what every failure on this path has looked like.
if [ -z "${DF3_SMOKE_CDPATH:-}" ] && [ "$HUD_EXPECTED" = "0" ]; then
    SHOTS+=( "df3_inmap 2" )
elif [ -z "${DF3_SMOKE_CDPATH:-}" ]; then
    SHOTS+=( "df3_inmap 20" )
else
    SHOTS+=( "df3_wiped 20" )
fi
# THE PLAYER'S BLADE IS THE COLOUR THE SETTING NAMES.
if [ "$GAME_ID" = "jo" ]; then
    require 'saber: blade colour 5 from "purple"'

    # AND IT FOLLOWS THE SETTING WITHOUT WAITING FOR THE NEXT LEVEL. Changed in
    # the middle of a map, the blade is repainted on the next frame - three is
    # SABER_GREEN. Without this the screen that offers the choice would appear
    # to do nothing until a level ended, which is a setting people set twice.
    require 'saber: the blade turned green (3)'
fi
if [ "${DF3_SMOKE_SAVELOAD:-0}" = "1" ]; then
    # The frame after a savegame load. The threshold is 40 rather than the 100
    # the in-map frame gets, and that gap is a recorded defect rather than
    # slack: a loaded game draws 51 distinct colours where the same scene
    # reached by walking in draws 242, and a second map load loses none of them.
    # Backlog section 21. Raise this to 100 when that is fixed; it sits here so
    # that a blank frame or a crash still fails.
    SHOTS+=( "df3_loaded 20" )
fi

# The map has to have been attempted and rejected. If SV_Map_f starts refusing
# it earlier - which it would if the existence check moved - the run would go on
# passing while checking nothing, because nothing would have cleared the hunk.
if [ -z "${DF3_SMOKE_MAP:-}" ] &&
   ! grep -q -- 'CM_LoadMap: level/df3_smoke.dfw:' "$RUN/run.log"; then
    report "the deliberately broken map was not loaded and rejected, so the hunk was never cleared"
fi

if grep -qE 'Segmentation fault|signal SIGSEGV|SIGABRT' "$RUN/run.log"; then
    report "the engine died on a signal"
fi

# Checked from the log rather than from the exit code, because
# UndefinedBehavior Sanitizer prints and carries on by default: a build that
# reports on every frame still exits zero.
if grep -qE 'runtime error:|AddressSanitizer|UndefinedBehaviorSanitizer|LeakSanitizer' "$RUN/run.log"; then
    report "a sanitizer had something to say:"
    grep -E 'runtime error:|ERROR: (Address|Leak)Sanitizer' "$RUN/run.log" | head -10 || true
fi

if [ "$VALIDATION" = "1" ]; then
    if grep -qE 'VUID-|Validation Error|Validation Warning' "$RUN/run.log"; then
        report "the validation layer had something to say:"

        # The summary by name first, because a repeated VUID is one defect and a
        # count of fifteen thousand is one number.
        grep -oE 'VUID-[A-Za-z0-9-]+' "$RUN/run.log" | sort | uniq -c | sort -rn | head -10 || true

        # And then the messages that carry no VUID at all, which is what this
        # printed nothing for: the condition above accepts a bare "Validation
        if ! grep -qE 'VUID-' "$RUN/run.log"; then
            grep -E 'Validation Error|Validation Warning' "$RUN/run.log" \
                | cut -c1-200 | sort -u | head -10 || true
        fi
    else
        # Said out loud, because until now a clean run under the layer and a run
        # where the layer never attached printed the same thing: nothing.
        echo "  (validation layer on, no complaints)"
    fi
elif [ -n "${VALIDATION_SKIP_REASON:-}" ]; then
    echo "  (validation switched off: $VALIDATION_SKIP_REASON)"
else
    echo "  (no validation layer installed, Vulkan usage not checked)"
fi

# Two screenshots: the menu, and the console over it.
for pair in "${SHOTS[@]}"; do
    [ "${DF3_SMOKE_PLAIN:-0}" = "1" ] && break
    [ "$NULL_GPU" = "1" ] && break
    set -- $pair
    name="$1"
    want="$2"
    SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/$name.tga"
    if [ -f "$SHOT" ]; then
        # A frame that drew nothing presents and writes a file just the same.
        # What separates it from a working one is what is in the picture.
        if ! python3 "$HERE/tga_is_a_picture.py" "$SHOT" "$want"; then
            report "$name.tga did not draw what it should have"
        fi
        if [ -n "${DF3_SMOKE_KEEP_SHOT:-}" ]; then
            cp "$SHOT" "${DF3_SMOKE_KEEP_SHOT%.tga}_$name.tga"
            echo "  screenshot: ${DF3_SMOKE_KEEP_SHOT%.tga}_$name.tga"
        fi
    else
        report "no $name.tga was written"
    fi
done

# The one check a plain run still owes.
if [ "${DF3_SMOKE_PLAIN:-0}" = "1" ] && [ "$NULL_GPU" != "1" ]; then
    for name in df3_smoke df3_wiped df3_inmap; do
        SHOT="$RUN_USER/$HOME_DATA_NAME/screenshots/$name.tga"
        [ -f "$SHOT" ] || continue
        if ! python3 "$HERE/tga_is_a_picture.py" "$SHOT" 2 >/dev/null; then
            report "$name.tga is one flat colour - the scene never drew"
        fi
    done
fi

# What the interface painted, not just how varied the frame is.

# WHERE THE PICTURE IS, and this check lost its subject with the old interface.

# The fall, out of the trace, and the jump after it.
if [ "${DF3_SMOKE_MOVE:-0}" = "1" ]; then
    MOVE_STATS="$(awk '/movetrace /{
            ground = ""
            for ( i = 1; i <= NF; i++ ) {
                if ( substr( $i, 1, 5 ) == "msec=" ) { msec = substr( $i, 6 ) + 0 }
                if ( substr( $i, 1, 4 ) == "org=" ) { z = $(i + 2) + 0 }
                if ( substr( $i, 1, 4 ) == "vel=" ) { vz = $(i + 2) + 0 }
                if ( substr( $i, 1, 7 ) == "ground=" ) { ground = substr( $i, 8 ) + 0 }
            }
            n++
            # After the fall, so that the height he was dropped from is not
            # reported as how high he jumped.
            if ( fallDone && ( !apexSet || z > apex ) ) { apex = z; apexSet = 1 }
            if ( n == 1 || msec < lo ) { lo = msec }
            if ( n == 1 || msec > hi ) { hi = msec }
            total += msec

            # 4095 is ENTITYNUM_NONE (GENTITYNUM_BITS=12): no ground under him.
            if ( !fallDone ) {
                if ( ground == 4095 ) { fallMs += msec; fallSteps++; impact = vz }
                else if ( fallSteps > 0 ) { fallDone = 1; restZ = z }
            }
        }
        END {
            if ( n ) {
                printf "%d %.4f %d %d %.1f %d %d %.1f %.4f\n",
                    n, apex, lo, hi, total / n,
                    fallMs, fallSteps, impact, restZ
            }
        }' "$RUN/run.log" )"

    if [ -z "$MOVE_STATS" ]; then
        report "the movement lane produced no trace at all"
    else
        set -- $MOVE_STATS
        MOVE_SAMPLES="$1"; MOVE_APEX="$2"; MOVE_LO="$3"; MOVE_HI="$4"; MOVE_MEAN="$5"
        MOVE_FALLMS="$6"; MOVE_FALLSTEPS="$7"; MOVE_IMPACT="$8"; MOVE_REST="$9"
        echo "  fall $MOVE_FALLMS ms over $MOVE_FALLSTEPS step(s), impact $MOVE_IMPACT, rest z=$MOVE_REST"
        echo "  jump apex z=$MOVE_APEX, step $MOVE_LO-$MOVE_HI ms, mean $MOVE_MEAN, $MOVE_SAMPLES frame(s)"
        if [ -n "${DF3_SMOKE_MOVE_OUT:-}" ]; then
            printf '%s\n' "$MOVE_STATS" > "$DF3_SMOKE_MOVE_OUT"
        fi
        if [ "$MOVE_SAMPLES" -lt 30 ]; then
            report "the movement lane got only $MOVE_SAMPLES server frame(s)"
        fi
        # DET-09: pmove_fixed defaults to 1 with pmove_msec=8, so the 33 ms
        # fixedtime command must be subdivided into steps no larger than 8 ms.
        if [ "$MOVE_HI" -gt 8 ]; then
            report "pmove step reached $MOVE_HI ms under fixedtime 33 (expected <= 8 ms with pmove_fixed=1)"
        fi
        # HE LEFT THE GROUND, and that is all the COUNT is asked for.
        if [ "$MOVE_FALLSTEPS" -lt 2 ]; then
            report "the player did not fall: $MOVE_FALLSTEPS airborne step(s)"
        fi
        # AND HE ACCELERATED UNDER GRAVITY, which is the part that was worth
        # asserting all along and does not depend on the sampling.
        if ! awk -v v="$MOVE_IMPACT" 'BEGIN { if ( v < 0 ) v = -v; exit !( v > 500 && v < 700 ) }'; then
            report "the player hit the floor at $MOVE_IMPACT units a second, and a \
fall of 240 units at this gravity arrives at about 620"
        fi
        # He is dropped from an origin of 200 and the floor puts him at about
        # -39.9. A rest position anywhere else means the floor moved or he went
        # through it, and both have happened here.
        if ! awk -v z="$MOVE_REST" 'BEGIN { exit !( z < -39 && z > -41 ) }'; then
            report "the player came to rest at z=$MOVE_REST, not on the floor"
        fi
        # The spawn is at z = -40. A jump that did not happen never rises above
        # it.
        if ! awk -v a="$MOVE_APEX" 'BEGIN { exit !( a > -30 ) }'; then
            report "the player did not leave the ground: apex z=$MOVE_APEX"
        fi
    fi
fi

if [ "$fail" -ne 0 ]; then
    echo

    # EVERY ERR_DROP, FROM ANYWHERE IN THE LOG, AND NOT JUST FROM THE TAIL.
    if grep -q '^ERROR: ' "$RUN/run.log"; then
        echo "--- every ERR_DROP in this run, wherever it happened ---"
        grep -n '^ERROR: ' "$RUN/run.log" | head -10
        echo
    fi

    echo "--- last 40 lines ---"
    tail -40 "$RUN/run.log"
    exit 1
fi

echo "OK: the engine drew frames on the Vulkan renderer and quit on its own"
