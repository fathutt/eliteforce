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
#
# "While a run is going, no file that run executes is touched" is the oldest
# rule in DF3-Claude-Rules.md and the most expensive one to break, because bash reads a
# script as it goes: a run that starts against one version and finishes against
# another executes a file that never existed. It does not fail cleanly - it
# fails as a syntax error a thousand lines from anything, or worse, as half the
# lanes of a sweep measured against one set of checks and half against another,
# and a report of failures that are not real. That has cost two sweeps and two
# single runs.
#
# Four breaches say the rule is not enough. A rule that has to be remembered by
# whoever is editing, at the moment they are thinking about something else, will
# be broken again - so the file stops being the thing that is executed. It is
# copied once, at the top, and the copy is what runs; an edit landing a second
# later changes the original and nothing else.
#
# HERE is passed through rather than derived, because the copy does not live
# beside tools/verify and everything in this file finds its tools relative to
# HERE. The copy deletes itself on the way out, and TMPDIR rather than a fixed
# name so two runs never share one.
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
    ja) COM_GAME="academy"; GAME="$BUILD/src/game/ja/game/jagame$ARCH.so" ;;
    jo) COM_GAME="outcast"; GAME="$BUILD/src/game/jo/game/jogame$ARCH.so" ;;
    *)  echo "DF3_SMOKE_GAME must be ja or jo, not $GAME_ID" >&2; exit 2 ;;
esac

RENDERER="$BUILD/src/render/vulkan/rdsp-vulkan_$ARCH.so"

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

# WHERE THE ENGINE WRITES, which is no longer <homepath>/base.
#
# The home path's game directory is the game's own name now, not "base": under
# the home path there is no retail data, only what the engine wrote, and a
# "base" level there was nesting nobody could see a reason for. So screenshots,
# saves and the config live at <homepath>/jedi academy - and the name has a
# space in it, which is why every use of this variable below is quoted.
case "${DF3_SMOKE_GAME:-ja}" in
    jo) HOME_DATA_NAME="jedi outcast" ;;
    *)  HOME_DATA_NAME="jedi academy" ;;
esac
DISPLAY_NUM="${DF3_SMOKE_DISPLAY:-:99}"
XVFB_PID=""
# DF3_SMOKE_KEEP_RUN leaves the whole run directory behind - engine, fixtures,
# log, saves, screenshots. Debugging a failure by re-deriving the command line by
# hand is how an afternoon goes missing.
cleanup() {
    [ -n "$XVFB_PID" ] && kill "$XVFB_PID" 2>/dev/null || true
    # DF3_SMOKE_SHOT_DIR keeps the screenshots and nothing else, which is what a
    # comparison between two runs wants: the run directory is a hundred megabytes
    # of engine and fixtures, and the frames are the only part worth keeping.
    if [ -n "${DF3_SMOKE_SHOT_DIR:-}" ] && [ -d "$RUN/home/$HOME_DATA_NAME/screenshots" ]; then
        mkdir -p "$DF3_SMOKE_SHOT_DIR"
        cp "$RUN/home/$HOME_DATA_NAME/screenshots"/*.tga "$DF3_SMOKE_SHOT_DIR/" 2>/dev/null || true
    fi
    if [ -n "${DF3_SMOKE_KEEP_RUN:-}" ]; then
        echo "  run directory kept: $RUN"
    else
        rm -rf "$RUN"
    fi
}
trap cleanup EXIT

mkdir -p "$RUN/home" "$RUN/xdg"
cp -r "$HERE/fixtures/base" "$RUN/base"

# The item and weapon tables, written for THIS game rather than shipped as one
# file for both.
#
# They used to be checked in under fixtures/base, one copy shared by jka and
# jk2, hand written, and covering the weapons the fixture map happened to need.
# That was fine until a real map asked for one it did not have and the level
# died on "Couldn't find item for weapon 27" - see the long note in
# make_item_tables.py. The two games also have different WP_ enums, so a shared
# file was wrong for one of them by construction.
python3 "$HERE/make_item_tables.py" --game "$GAME_ID" --out "$RUN/base/ext_data" \
    >/dev/null

# The lane that used to reproduce the character-skin handle offset.
#
# Two halves were needed and both had to be here or the number did not appear.
#
# The first was a loading screen that registered four skins before the map
# registered its first. It was the OLD INTERFACE'S loading screen, and with that
# interface deleted nothing registers a skin in that window any more - so index
# and handle agree exactly and there is nothing to see. See the note beside the
# setup below, and UI-58.
#
# The second is A CHARACTER THE MAP OWNS. That was the missing half for a while
# and it is worth stating plainly: DF3_SMOKE_CHAR is not enough, because the
# player connects AFTER cgame has initialised. His skin reaches the
# CS_CHARSKINS configstrings after the loop in CG_RegisterGraphics has already
# run, so cgs.skins stays empty and the comparison never happens. Measured: with
# DF3_SMOKE_CHAR alone there is not one line about skins in the whole engine
# log. A map's NPC is spawned with the rest of the entities, before any of that,
# which is what every retail level does.
#
# So: a generated map with two NPC_spawner entities in it, and
# ext_data/npcs/df3.npc to say what they wear. Two, because the defect is an
# OFFSET and one number cannot tell a constant shift from a drift.
# A COMPILED SCRIPT, which is what every retail level is made of and what this
# bench has never executed one line of.
#
# ICARUS is the interpreter behind the doors that open on cue, the characters
# who speak, the sequences that make a level a level rather than a room. The
# fixture had no script and there is no way to reach the interpreter without
# one, so the whole subsystem sat in exactly the position the weather code, the
# menu model and the goggles were in before each of them turned out to be
# broken: guaranteed never to have run.
#
# The blocker was that scripts are COMPILED - the game reads .ibi and the
# compiler that makes one is a separate tool nobody has. make_test_ibi.py
# writes the .ibi directly; see its docstring for the format and for why the
# command ids are read out of the engine's own header instead of written down.
#
# print() is the statement to build the first one out of, because it is
# observable twice: ICARUS logs it at WL_DEBUG and hands the text to
# CenterPrint, so a script that ran leaves a line in the log AND text on the
# screen. A log line alone would only say that the interpreter reached the
# statement.
# THE SCRIPT LANE IN TWO HALVES - BENCH-TIME step 3, 24.09.
#
# The lane is seventeen small ICARUS checks, one map each, and no one of them
# is long: measured on a kept run, the dearest were play 66 s, rotate 60, move
# 43, script 42 and flush 38, out of 478. Nothing in it is a wait to cut. What
# made it one of the four longest lanes of the sweep is that the seventeen ran
# one after another, so it is cut into two halves of about the same length
# that the queue runs side by side:
#
#   a   script, lost, camera, affect, task, use, remove, kill, move
#   b   play, rotate, wrand, flush, run
#
# Each check below is under the half that runs its map, so a half asserts
# exactly what it drew. wrand and flush stay together on purpose: the random
# wait is counted over the whole run log, and flush's one-second wait is the
# only other wait in 500..1500 - apart, the two halves would count differently
# from the whole. DF3_SMOKE_SCRIPT_PART unset or "all" is the whole lane, as
# before, and is what CI runs.
SCRIPT_PART="${DF3_SMOKE_SCRIPT_PART:-all}"
case "$SCRIPT_PART" in
    all|a|b) ;;
    *) echo "DF3_SMOKE_SCRIPT_PART is all, a or b, not '$SCRIPT_PART'" >&2; exit 2 ;;
esac
script_part() { [ "$SCRIPT_PART" = all ] || [ "$SCRIPT_PART" = "$1" ]; }

if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    mkdir -p "$RUN/base/scripts"

    # The bang is the engine's own escape and it is load-bearing here.
    #
    # CenterPrint sends the text to the client ONLY when it starts with '@' or
    # '!' - a string-table key, or a literal that has not been precached.
    # Anything else falls through to a developer log line and never reaches the
    # screen. That is 2003 behaviour in both games, under a comment from
    # November 2001 calling itself a temporary placeholder until objectives are
    # in. Without the bang this lane could only ever prove that the interpreter
    # reached the statement, which is the weaker half of the question.
    # WAIT FIRST, and that is not padding.
    #
    # A statement at the top of a spawn script runs about a second into the
    # level, which is while the client is still LOADING the map: measured, the
    # text was handed to a client that had nothing on screen yet, and by the
    # time there was a screen the three seconds a centre print lasts had
    # started without anybody watching. The wait moves the statement to a
    # moment the lane can photograph.
    #
    # AND ONE STATEMENT WHOSE DATA IS AN ODD NUMBER OF BYTES, first, so that
    # everything after it is misaligned.
    #
    # A compiled script is a packed byte stream with no padding anywhere in it,
    # so after a string of odd length every int in the rest of the file sits at
    # an address that is not a multiple of four. The interpreter read those ints
    # by casting the pointer, which is undefined behaviour that happens to work
    # on x86 - and it survived twenty-three years because of that.
    #
    # It also survived this bench, and the reason is exactly this line: every
    # string this fixture had ever written came to an even number of bytes with
    # its terminator, so every script it produced was aligned from end to end
    # and the sanitizer lane had nothing to say. The defect was found on a
    # retail map, by the undefined-behaviour sanitizer, on a student putting his
    # weapon away.
    #
    # "xy" is two characters and three bytes with its terminator. That is the
    # whole of what makes this fixture able to ask the question, and it is why
    # the value is not something more descriptive: it has to be an EVEN number
    # of characters, and a check on a fixture should say which of its properties
    # is the one being relied on.
    # AND A SECOND set(), THIS ONE ASSERTED - ARC-13.
    #
    # set is the most-used command in the game by a wide margin: 6965 uses across
    # the 1018 compiled scripts in the retail archives, against 3825 waits and 618
    # prints. Until now this lane contained one and checked nothing about it - the
    # one above is a misalignment generator and says so.
    #
    # SET_CENTERTEXTCOLOR is the parameter to assert it with, because its effect
    # lands on the thing this lane already photographs. The text below is drawn in
    # whatever colour it was left, so a set that worked makes those same ten shots
    # magenta and a set that did not leaves them white - Q3_Interface's SetTextColor
    # falls through to white for anything it does not recognise, silently, which is
    # also why the log cannot answer this and the screen has to.
    #
    # It is a claim about the PARAMETER HANDLER and not about the interpreter. The
    # existing checks say a statement was reached and its text reached the screen;
    # this one says a value travelled from the compiled script into the code that
    # acts on it, which is the half that Q3_Interface.cpp is.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_script.ibi" \
        --wait 2000 --set DF3_ALIGN=xy --set SET_CENTERTEXTCOLOR=MAGENTA \
        --print "!DF3 SCRIPT RAN" >/dev/null

    # A second script, and the reason for it: wait() on a task group that was
    # never declared is the one path in the interpreter that fails and says
    # NOTHING - TaskManager.cpp returns TASK_FAILED under a //TODO: Emit
    # warning. A scripted sequence that quietly stops is the worst kind of
    # defect a level can have, so the lane makes one on purpose.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_lost.ibi" \
        --bad-group df3_no_such_group >/dev/null

    # ARC-13 step two: camera(), the second-most-used command in the retail
    # scripts - 2760 of them - and the first one this bench has ever executed.
    #
    # ENABLE is the form to start with because it is the only one that takes no
    # arguments: CTaskManager::Camera reads a float naming the type and switches
    # on it, so a fixture that gets the type across has proved the shape all
    # fourteen forms share. Everything else about camera() is vectors and
    # durations on top of this.
    #
    # THREE SECONDS, and on a fixed clock. The two shots have to fall either side
    # of the moment the camera comes on, and "either side" cannot be counted in
    # frames whose length the machine decides - that is the same lesson written
    # up over the centre-print config, and it cost this lane a day when it was
    # learnt there.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_camera.ibi" \
        --wait 3000 --camera-enable >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_camera.bsp" \
        --script df3_camera >/dev/null

    # ARC-13 step two, second half: use(), 1360 uses in the retail scripts and
    # the first command this bench has run that NAMES something.
    #
    # That is the part that had to be built rather than written.
    # CQuake3GameInterface::GetByName upper-cases the string and looks it up in a
    # list keyed by targetname, and nothing make_test_bsp.py wrote had ever had
    # one - so use(), affect(), and every other command that points at a thing
    # instead of describing one were unreachable from here. The generator now
    # gives a prop a name.
    #
    # The prop is the target because what use() does to a misc_model_breakable is
    # visible: its use function ends in misc_model_breakable_die, and the prop is
    # cyan and nothing else in this fixture is.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_use.ibi" \
        --wait 3000 --use df3_target >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_use.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_use >/dev/null

    # ARC-13: affect(), 1733 uses in the retail scripts, and the first statement
    # this bench has written that FRAMES others.
    #
    # affect( NAME, FLUSH ) { ... } hands the statements inside it to another
    # entity's sequencer, and CSequencer::Route reads them out of the stream
    # until it meets an ID_BLOCK_END. So the fixture writes a frame, and the
    # print inside it runs as the PROP rather than as the map.
    #
    # What makes it checkable is the failure mode. When the name does not
    # resolve, ParseAffect fast-forwards the whole block into a sequence it then
    # destroys - so the body does not run - and says "invalid affect() target".
    # Both halves are asserted: the body ran, and that warning is absent.
    # ARC-13: sound(), 1130 uses, and the one of the four this bench can only
    # meet halfway.
    #
    # It goes into the SAME script as the affect, because it needs no map of its
    # own: what can be asserted about it is not on the screen. The bench runs
    # with s_initsound 0 and no audio device, and the game side is quiet by
    # design - PlayIcarusSound ends in G_SoundIndex, which registers a
    # configstring and says nothing at all about a file that is not there.
    #
    # So the claim is the interpreter's: the command ran, and both of its strings
    # came out of the compiled file in the right order. That order is worth
    # pinning down rather than remembering, because TaskManager reads them into
    # sVal and sVal2 and hands them on SWAPPED - PlayIcarusSound( ..., sVal2,
    # sVal ) against a signature of ( name, channel ) - so member 0 is the
    # channel and member 1 is the file.
    #
    # What this does NOT say is that a sound was heard, and no lane here can say
    # it. Writing that down is the point: an untestable half named is a hole
    # somebody can decide to fill, and an untestable half left unmentioned is a
    # lane that looks complete.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_affect.ibi" \
        --wait 3000 --sound CHAN_AUTO:sound/df3/df3_beep.wav \
        --affect df3_target --print "!DF3 AFFECT RAN" \
        --end-affect >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_affect.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_affect >/dev/null

    # ARC-13 step three: task() and do(), 1072 and 1083 uses, and between them
    # the mechanism behind every "the scripted sequence just stopped".
    #
    # A task group is DECLARED and then does nothing. It sits until a do() asks
    # for it by name, and if that name is wrong the sequencer says so and the
    # body never runs - which from inside the game looks like a level where
    # nothing was supposed to happen. This bench has caught the neighbouring case
    # since the lane was written, a wait() on a group nobody declared; this is the
    # other half of the same fault.
    #
    # The print is INSIDE the group, which is what makes the pair checkable with
    # one assertion: it cannot be reached by declaring the group and it cannot be
    # reached by running a group that has no body. Both commands have to work.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_task.ibi" \
        --wait 2000 --task df3_group --print "!DF3 TASK RAN" --end-task \
        --do df3_group --declare TK_FLOAT:df3_var \
        --if a:TK_EQUALS:b --print "!DF3 IF TRUE" --end-if \
        --else --print "!DF3 IF FALSE" --end-if \
        --signal df3_sig --waitsignal df3_sig \
        --print "!DF3 SIGNAL RAN" \
        --loop 3 --print "!DF3 LOOP TICK" --end-loop \
        --print-get TK_FLOAT:SET_SKILL >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_task.bsp" \
        --script df3_task >/dev/null

    # ARC-13 step four: if / else, 205 and 78 uses, and the first thing this
    # bench asks the interpreter to DECIDE rather than to do.
    #
    # Both branches in one script and both asserted, which is stronger than a
    # mutation could be on its own: a conditional that always runs its body would
    # satisfy a check on the true branch, and one that never runs anything would
    # satisfy a check that the false branch is absent. Only a comparison that
    # actually discriminates puts one line in the log and keeps the other out.
    #
    # The condition is false on purpose - "a" equals "b" is not true - so the
    # line that must appear is the ELSE. Written the other way round, a broken
    # conditional falling through to its body would look like a pass.

    # And signal() / waitsignal(), 547 and 522 uses, in the SAME script.
    #
    # One script is enough because signals LATCH: CIcarus::Signal writes the name
    # into a map, CheckSignal only asks whether it is there, and WaitSignal is
    # what erases it. So a script can raise a signal and then wait on it - the
    # wait finds it already standing and goes straight through. Read out of
    # IcarusImplementation.cpp rather than assumed; a signal that did not latch
    # would have needed two participants and the affect fixture to arrange them.
    #
    # The print after the wait is the whole assertion: a waitsignal that is not
    # satisfied does not fail and does not warn. It simply never comes back, and
    # every statement after it in that script never runs. Which is the third
    # shape of "the sequence quietly stopped" this lane now covers, after the
    # undeclared task group and the do() that names nothing.

    # And loop(), 87 uses, and get(), which is not a use count at all.
    #
    # loop() is the last of the frame-writing statements, and the only one whose
    # assertion has to be a number: a loop that runs its body once and one that
    # runs it three times both put the line in the log.
    #
    # get() is the odd one out of everything above. It is not a statement and it
    # has no block: it is three members - a marker, a type, a name - dropped
    # where an argument would be, which any command's operand can be. So the
    # count that matters is not "how many get()s are in the retail scripts" but
    # how many arguments this bench could not have written before it: every
    # condition compared against a real value, every declare() worth declaring,
    # every set() whose value is fetched rather than typed. That is why it comes
    # in beside loop() rather than waiting its turn by frequency.

    # ARC-13 step five: remove() and kill(), 599 uses and 10.
    #
    # ONE COMMAND, ONE MAP, ONE NUMBER - and that is a correction, written here
    # because the mistake is worth keeping.
    #
    # The first version put both props in one map and spanned them with a single
    # cyan count, on the argument that the frame can only be empty if BOTH
    # commands worked. That argument is true and it is not the point. The run
    # came back 11476 before and 5700 after, with both log lines present: two
    # commands ran, one prop went, and the number could not say which. Attributing
    # it meant comparing a pixel count against the same model measured in ANOTHER
    # map, which is deducing across fixtures instead of measuring in one.
    #
    # The general form: a fixture that proves two things with one number cannot
    # say which of the two failed - and for commands whose failure mode is
    # SILENCE, that is exactly the property the fixture exists to provide. Two
    # maps cost one more load and answer the question outright.
    #
    # Both props stand where every other prop in this file stands, so the numbers
    # are the use() lane's numbers and nothing has to be reasoned about geometry.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_remove.ibi" \
        --wait 3000 --remove df3_gone >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_remove.bsp" \
        --prop models/df3/anim.md3:::df3_gone \
        --script df3_remove >/dev/null

    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_kill.ibi" \
        --wait 3000 --kill df3_dead >/dev/null
    # AND THE KILLED PROP HAS HEALTH, which is the second thing the split run
    # found and which is not a defect in the game.
    #
    # misc_model_breakable_init sets e_DieFunc ONLY inside "if ( ent->health )".
    # Without a health key the prop is not damageable and has no die function, so
    # Kill() finds it, sets its health to zero, and then skips the die call -
    # nothing happens, nothing is warned about, and the log line reads exactly as
    # it does on success. That is the game behaving correctly and a fixture
    # asking an unkillable thing to die.
    #
    # Only THIS prop gets health. Every other prop here is deliberately inert,
    # and health would make them shootable, give them CONTENTS_SHOTCLIP and a
    # pain function, and move lanes that have nothing to do with dying.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_kill.bsp" \
        --prop models/df3/anim.md3:::df3_dead:100 \
        --script df3_kill >/dev/null

    # ARC-13 step five: move(), 372 uses, and the first command here that carries
    # a VECTOR.
    #
    # It has to be INSIDE an affect. Every task addresses the sequencer's owner,
    # so a move() written at the top of a map's script moves the WORLDSPAWN -
    # which is not an error, produces no warning, and looks exactly like a move
    # that did nothing. The affect hands the statement to the prop, and that is
    # the whole reason this fixture is shaped the way it is.
    #
    # The prop stands at 0,160,-32 and is asked to go 64 units up, to 0,160,32.
    # Sideways would risk leaving the frame; up cannot.
    #
    # THE NUMBER WAS PRINTED FOR A ROUND AND IS ASSERTED NOW. This comment said
    # the opposite for two commits after the assertion went in beside it, which
    # is its own small lesson: a note that describes a check as absent when it is
    # present sends the next reader off to build a thing that is already there.
    # What the lane claims is written where the claim is - two boxes, further
    # down this file - and the log line here is only its first half.
    #
    # THE MUTATION THAT MADE IT A CHECK is the reason the screen half exists at
    # all, and it is not "delete the statement". Deleting it takes the log line
    # with it, and then a lane that only read the log would go red for the right
    # reason by accident. The discriminating mutation moves the statement OUT of
    # the affect and leaves it otherwise untouched: the interpreter runs it, the
    # log line prints exactly as before, and the worldspawn goes to <0 160 32>
    # while the prop stands still. That is the failure the screen half is written
    # against, and it is the one the report text names.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_move.ibi" \
        --wait 3000 --affect df3_target --move 0,160,32:1000 \
        --end-affect >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_move.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_move >/dev/null

    # ARC-13 step six: play(), 109 uses, and the first fixture here that has to
    # WRITE AN ASSET rather than a script.
    #
    # It is the last of the four commands whose effect could not be seen, and it
    # was never the bench's fault. sound() cannot be checked because nothing here
    # can hear. play() could not be checked because nothing here could write the
    # .rof it names - a gap in the toolbox, closed by make_test_roff.py, whose
    # output is accepted by the tree's own parser and whose two corrupted
    # variants are refused by it.
    #
    # The path is not the one the script says. G_LoadRoff writes
    # "%s/%s.rof" with Q3_SCRIPT_DIR, so a script asking for "df3_up" opens
    # scripts/df3_up.rof, and the fixture has to put it exactly there.
    #
    # THE STATEMENT GOES INSIDE THE AFFECT for the same reason move() does: it
    # addresses the sequencer's owner, and at the top of a map's script that is
    # the worldspawn.
    #
    # WHAT IS ASSERTED THIS ROUND, and what is only printed. Two sentences are
    # claims: the command ran with both of its strings, and the loader did not
    # complain. The second is worth having on its own because the game side is
    # silent - CQuake3GameInterface::Play is if ( type matches ) { if ( loaded )
    # { ... } } with no else on either if - but the LOADER is not: both games
    # print "Could not open .ROF file" when the name misses. So a missing asset
    # is catchable even though a missing effect is not.
    #
    # Where the prop ends up IS ASSERTED, in two boxes further down, on four
    # numbers measured at rest on both games. It took three rounds and it was
    # worth every one of them: the first printed a number, the second found that
    # the number made no sense, and the third found that the nonsense was in the
    # measuring and not in the engine. Twenty frames of four units is eighty in
    # the file and seventy-six on the screen - the last frame's travel is
    # cleared with trDelta before it is integrated - and the picture is taken
    # long after the motion has stopped, because any earlier picture measures
    # the clock instead.
    python3 "$HERE/make_test_roff.py" "$RUN/base/scripts/df3_up.rof" \
        --frames 20 --move 0,0,4 >/dev/null
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_play.ibi" \
        --wait 3000 --affect df3_target --play PLAY_ROFF:df3_up \
        --end-affect >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_play.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_play >/dev/null

    # ARC-13 step seven: rotate(), 25 uses, and the last command in this file
    # with no check of any kind.
    #
    # It reads exactly what move() reads - the TK_VECTOR marker, three floats,
    # a duration - and PRINTS SOMETHING ELSE. move says
    # "move( <0.000000 160.000000 32.000000>, 1000.000000 );" and rotate says
    # "rotate( <0.000000,90.000000,0.000000>, 1000);": commas instead of spaces,
    # an int duration instead of a float, and no space before the semicolon. A
    # fixture written from the neighbour would be red for a reason that has
    # nothing to do with rotation, which is why the two spellings are written
    # out in make_test_ibi.py beside the statement rather than remembered.
    #
    # NINETY DEGREES OF YAW, and the prop is a flat square facing the camera. At
    # ninety it is edge-on, and edge-on is the wrong thing to ask for: zero cyan
    # pixels is what a prop that has been REMOVED looks like too, and this bench
    # has a fixture for that four maps up. Forty-five leaves a square that is
    # narrower and still there - two failures apart instead of together.
    #
    # WHAT IS ASSERTED THIS ROUND is the log line only, and what the prop looks
    # like afterwards is PRINTED. That is the same order play() went through,
    # and play() is the reason it is not being skipped here: the number that
    # looked wrong for two rounds looked wrong because it was read through a
    # calibration taken mid-flight. The wait is long for the same reason - 600
    # units is 7500 ms against a script that turns for one second after three.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_rotate.ibi" \
        --wait 3000 --affect df3_target --rotate 0,45,0:1000 \
        --end-affect >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_rotate.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_rotate >/dev/null

    # THE ONLY PAIR THIS FILE CHECKS, and it is here because merging the two
    # interpreters needs it before anything else.
    #
    # Every fixture above tests ONE command. This one tests a command inside
    # another: wait( random( 500, 1500 ) ). The interpreter treats that
    # combination specially, and the special case is a bare number compared with
    # ==, which is exactly the kind of thing a merge gets wrong quietly.
    #
    # HOW IT WORKS. CBlockMember::ReadMember sees a member whose id is
    # ID_RANDOM, ignores the four bytes on disk, and writes the game's
    # MaxFloat() there instead - a SENTINEL meaning "not rolled yet".
    # CTaskManager::Wait keys on it: data still equal to the sentinel means
    # roll, store the result back in member zero, and on completion put the
    # sentinel back so a loop re-rolls. That is what makes random() inside a
    # wait() roll ONCE rather than on every poll.
    #
    # AND THE TWO GAMES DO NOT USE THE SAME NUMBER. Academy asks the game -
    # MaxFloat(), which returns 34000000 with Raven's own "// CHANGE!" beside
    # it - and Outcast writes Q3_INFINITE, which is 16777216. Each is
    # internally consistent today. A merged tree has to pick one, and picking
    # wrong does not crash: the first check finds data that does not equal the
    # sentinel, uses the sentinel itself as the duration, and waits thirty-four
    # million milliseconds. The script never continues, in silence.
    #
    # So the observable is the pair of prints and the duration between them, and
    # this round PRINTS them. The interpreter already writes the resolved
    # number - "wait( N );" - on the frame the statement starts and on no other,
    # so N is visible without adding anything.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_wrand.ibi" \
        --print "!DF3 RANDOM BEFORE" --wait-random 500:1500 \
        --print "!DF3 RANDOM AFTER" >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_wrand.bsp" \
        --script df3_wrand >/dev/null

    # ARC-13: flush, 115 uses, and the only fixture here whose claim is about
    # ORDER rather than about a statement having run.
    #
    # It is not built on the flush() STATEMENT, and that is a correction made by
    # reading before writing. CSequencer::Affect switches on affect's type:
    # TYPE_FLUSH calls Flush() on the target's sequencer and clears SQ_PENDING,
    # TYPE_INSERT calls Recall() and does not flush. So the difference between
    # affect( X, FLUSH ) and affect( X, INSERT ) IS the flush - one throws away
    # what that entity was already doing, the other queues in front of it - and
    # the bench has been emitting TYPE_FLUSH for every affect it writes since the
    # affect fixture landed, exercising that path silently and asserting nothing
    # about it.
    #
    # Where the type is read is worth pinning, because the obvious place is the
    # wrong one: ParseAffect ignores it entirely. It is CheckAffect, the runtime
    # pre-processor, that reads member 1 as the type and member 2 as an id -
    # member 2 being one ParseAffect appended itself, the way ParseLoop appends
    # its loop id.
    #
    # THE CLAIM: one statement is queued on the prop behind a four-second wait,
    # then the prop is affected again with FLUSH. The queued print must never
    # arrive, and the print that did the flushing must. An absence on its own
    # proves nothing - a script that died would also produce it - so the second
    # half is what makes the first readable.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_flush.ibi" \
        --wait 2000 \
        --affect df3_target:TYPE_INSERT --wait 1000 \
        --print "!DF3 STILL QUEUED" --end-affect \
        --affect df3_target:TYPE_FLUSH --print "!DF3 AFTER FLUSH" \
        --end-affect >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_flush.bsp" \
        --prop models/df3/anim.md3:::df3_target \
        --script df3_flush >/dev/null

    # ARC-13: run(), 61 uses, and the only statement here that pulls in ANOTHER
    # compiled file.
    #
    # CSequencer::ParseRun strips the extension, asks the game to load the file
    # and splices it in as a new stream, so the second file's statements run
    # where the run() stands. That makes the fixture the simplest kind there is:
    # a script whose only job is to say it ran, called from another one.
    #
    # Two sentences again, and the second is not decoration. The print proves the
    # call resolved and the body executed; the absent error proves it resolved
    # the way it was meant to rather than by some other path - ParseRun is loud
    # about a name it cannot open, and that message is the failure this fixture
    # exists to keep out.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_runee.ibi" \
        --print "!DF3 RUN RAN" >/dev/null
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_run.ibi" \
        --wait 2000 --run df3_runee >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_run.bsp" \
        --script df3_run >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_script.bsp" \
        --script df3_script >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_lost.bsp" \
        --script df3_lost >/dev/null
fi

# AI-01: A CHARACTER WALKING TO A POINT, WHICH THIS BENCH HAS NEVER MEASURED.
#
# Everything the bench knows about movement is about the PLAYER - stage_move is
# his fall, his jump and his gravity. Nothing here has ever asked whether an NPC
# can get anywhere, and that question is about to decide a large piece of work:
# NAV-01 replaces both games' navigation with Recast/Detour, and there is no
# number to replace. "The AI is bad at pathing" is an impression. This lane is
# the first instrument that can turn it into a reading, and it has to exist
# BEFORE the replacement or the replacement cannot be judged.
#
# THE OBSERVABLE IS SET_NAVGOAL ITSELF, and that is why no engine code changes.
# Q3_Interface.cpp:6628 sets TID_MOVE_NAV and returns WITHOUT completing the
# task, so the script blocks there until the character arrives. A print after it
# is therefore a statement about arrival and nothing else: it cannot be reached
# by a script that merely ran. The print before it separates the two failures
# that would otherwise look identical - a script that never started from a
# character that never moved.
#
# THE GRAPH IS BUILT FROM THE MAP, which is the fact that made this cheap.
# Both games rebuild the navigation graph out of the map's entities whenever the
# cached .nav is missing or its checksum does not match the BSP - g_main.cpp:777
# in Outcast, NAV::LoadFromEntitiesAndSaveToFile in Academy. A synthetic map has
# no .nav and never will, so --navpath is the whole of the data this needs.
#
# AND THE NPC IS SOLID, spawnflags 0 rather than the fixture's usual 64.
# NPC_spawn.cpp:964 skips gi.linkentity for a NOTSOLID character: he is never
# put in the entity grid, the navigator's trace cannot find him, and he has no
# node. He would stand still and it would look exactly like a pathing failure.
if [ "${DF3_SMOKE_NAV:-0}" = "1" ]; then
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_nav.ibi" \
        --wait 1000 \
        --print "!DF3 NAV START" \
        --set SET_NAVGOAL=df3_navgoal \
        --print "!DF3 NAV ARRIVED" >/dev/null

    # Six nodes over 350 units, 70 apart. The spacing is the one number here
    # that had to be chosen rather than copied: two nodes are joined by an edge
    # only when the navigator can trace between them, so a chain strung too wide
    # is a row of islands and the character never leaves the first one - which
    # reads as a pathing failure and is a fixture fault. Seventy is well inside
    # the 512-unit room and well inside any trace.
    #
    # He starts at -180, BEHIND the first node rather than on it, so that the
    # first thing he has to do is the thing being measured: find his nearest
    # node from somewhere that is not one.
    #
    # df3walk AND NOT A RETAIL NAME. There is no stormtrooper on this bench:
    # the run has no retail assets, and every character it spawns is defined in
    # the fixture's own ext_data - twice over, because Academy reads
    # ext_data/npcs/*.npc with class names spelled CLASS_PRISONER and Outcast
    # reads ext_data/NPCs.cfg with them spelled prisoner. df3walk is also the
    # only one of them with a walkSpeed: every other fixture character has zero
    # on purpose, so that he cannot wander into somebody else's measurement.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_nav.bsp" \
        --navpath "-150,-80,-10,60,130,200:df3_navgoal" \
        --npc "df3walk:-180::df3_nav:0" >/dev/null
fi

# THE SKY WE SHIP FOR KEJIM, on the fixture, under the name the game uses.
#
# Every other check of a material we ship is a check of the fixture's own copy
# of it. This one loads the file that goes into base/shaders next to the game
# and asks the two questions that decide whether the work reached the player:
# was OUR definition the one in force under a name the retail data also
# declares, and did the layer it adds actually draw and move.
#
# The map's sky is named textures/skies/kejim, which is a retail name and which
# our df3_skies.shader replaces. The box it names - textures/skies/desert2 - is
# retail art and is NOT here, so the box does not draw and the fixture stays
# clean of the game's data. The cloud layer is ours and does draw, which is the
# half being measured.
if [ "${DF3_SMOKE_SHIPSKY:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_shipsky.bsp" \
        --shader textures/df3/wide --sky textures/skies/kejim >/dev/null
fi

# A SURFACE SHADED BY THE DIRECTION THE EYE IS LOOKING - SKY-07.
#
# Not the sky. Ordinary geometry, in the room, at its own depth, whose colour
# comes out of a cube by direction instead of out of a texture by coordinate.
# That is what Outcast's space behind the Raven's canopy has to become: six quads
# wrapped round the scene, wearing one image at two scales creeping at two
# speeds, which is the "parallax" a person sees.
#
# The cube here is the fixture's own six sky faces, reused rather than generated
# again. That is deliberate: those faces are six colours with a marker and a
# stripe, and which one you see looking which way is already pinned down by the
# sky checks in this file. So the backdrop can be asked the same question and
# its answer compared with an answer this bench already trusts.
if [ "${DF3_SMOKE_BACKDROP:-0}" = "1" ]; then
    mkdir -p "$RUN/base/shaders" "$RUN/base/maps"

    cat > "$RUN/base/shaders/df3_backdroptest.shader" <<'SHADER'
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

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_backdrop.bsp" \
        --shader textures/df3/wide --sky textures/df3/backdrop >/dev/null
fi

# A MAP WITH A SUN IN IT, which this fixture has never had - PBR-37.
#
# tr.sunLight is filled by ParseShader from a q3map_sun line and, until today,
# read by nothing at all: the colour and intensity of every retail map's sun
# were parsed and dropped. Nothing here could have noticed, because no material
# in this fixture carries the keyword.
#
# The shader file is written into the run rather than shipped, because the sun
# is GLOBAL STATE - one tr.sunLight for the renderer, set by whichever material
# with the keyword got parsed - and a fixture that always has a sun would change
# every lane that draws a model, silently, for a reason none of them mention.
#
# It has to be a sky and the map has to use it: shaders are parsed on demand, so
# a definition nothing references is a definition nobody reads.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    mkdir -p "$RUN/base/shaders" "$RUN/base/maps" "$RUN/base/models/df3"

    # 1 0.8 0.6 at intensity 100 from due east, 40 degrees up. Warm, off-axis and
    # not too bright: a white sun straight overhead would light both halves of a
    # model equally and the check below would not be able to tell a direction
    # from a brightness.
    cat > "$RUN/base/shaders/df3_sun.shader" <<'SHADER'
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
    python3 "$HERE/make_test_material.py" --beam "$RUN/base/textures/df3" >/dev/null

    # AND A CANOPY, because a shadow needs something between the light and the
    # floor and this map had nothing at all: a room open to the sky, where the
    # only honest answer to "what does the sun's shadow look like" is that there
    # is not one. It hangs at 96 and off centre in x - see the note over
    # CANOPY_Z for why a fixture symmetric about the axis being tested cannot
    # test it.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_sunroom.bsp" \
        --shader df3/lit_floor --sky textures/df3/sunsky --canopy df3/canopy >/dev/null

    python3 "$HERE/make_test_seam.py" "$RUN/base/models/df3/sunlit.md3" \
        --no-seam --frames 1 >/dev/null
fi

# THE LIGHT GRID OVER THE OVERBRIGHT BREAK, IN A FRAME.
#
# R_ColorShiftLightingBytes multiplies the grid by four in the BYTE domain and
# divides anything that does not fit by its own largest channel - which keeps
# the hue exactly and throws the brightness away. Every fixture in this bench
# has always sat UNDER that break (the ordinary grid's largest channel is 60,
# and 60 * 4 is 240), so the branch that does the scaling has never once
# executed in a headless run. Counted over the lightmaps of all 106 retail
# BSPs, 53.55% of Academy's texels and 24.15% of Outcast's are at or over it.
#
# The fixture puts two records over it that are TWINS - see GRID_HOT_A_AMBIENT
# in make_test_bsp.py:
#
#   the low half of x    (100, 25, 25)   x4 -> (400, 100, 100)  ->  (255, 63, 63)
#   the high half of x   (200, 50, 50)   x4 -> (800, 200, 200)  ->  (255, 63, 63)
#
# One is twice the other in the file and they come out of the load byte for
# byte identical. The lane stands a model in each half and photographs it, so
# the claim is made about a picture rather than about arithmetic.
#
# THE ROOM IS ITS OWN, and not the shared one, for the reason every other grid
# fixture in this file has its own: the grid is the thing that lights MODELS,
# and changing the shared map's grid moves every model in every other lane.
if [ "${DF3_SMOKE_GRIDHOT:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/df3"

    # THE FIXTURE IS A VARIABLE, and that is the mutation this lane is judged
    # by. --gridsplit is the same room with the same two halves BELOW the
    # break, where the dim half and the bright half read far apart; --gridhot
    # is above it, where they read the same. A check that gave the same answer
    # on both would not be about the break.
    # The shared material, deliberately: the floor is not what this lane
    # measures and giving it one of its own would be one more thing that could
    # differ between the two runs it compares.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_gridroom.bsp" \
        "--${DF3_SMOKE_GRIDHOT_FIXTURE:-gridhot}" >/dev/null

    python3 "$HERE/make_test_seam.py" "$RUN/base/models/df3/gridlit.md3" \
        --no-seam --frames 1 >/dev/null
fi

# WHICH DEFINITION OF A MATERIAL WINS WHEN TWO FILES DECLARE THE SAME NAME.
#
# The whole idea of putting our own detail on a retail level rests on this and
# nothing else: we ship a material under a name the game already uses, and
# either ours is the one in force or the level looks exactly as it did and
# nothing says so. That is the worst shape a defect can have - a change that
# does nothing, silently, on somebody else's machine.
#
# The code does not answer it. ScanAndLoadShaderFiles concatenates the files in
# REVERSE order of the list it got, and FindShaderInShaderText returns the FIRST
# match in the result, so the winner is whichever file came LAST out of
# FS_ListFiles. What decides that order - an archive against a loose file, or
# the names in alphabetical order - is a property of the filesystem layer, and
# guessing at it is how our materials would end up named wrong.
#
# So both are asked at once. Two definitions of one material, one inside a pk3
# and one loose beside it, in two runs whose only difference is which of the two
# names sorts first:
#
#   DF3_SMOKE_OVERRIDE=late    the loose file sorts after the packed one
#   DF3_SMOKE_OVERRIDE=early   the loose file sorts before it
#   DF3_SMOKE_OVERRIDE=loose   BOTH loose: first mm, second zz
#   DF3_SMOKE_OVERRIDE=swapped BOTH loose, the names the other way round
#
# Same colours in all four. The first two ask whether an archive loses to a
# loose file whatever either is called; the last two ask what decides between
# two loose files, which is the case that governs what OUR files should be named
# - a player with a mod in base/ is the situation our override has to survive.
#
# MEASURED, and both halves were worth measuring because the code does not say:
#
#   late     the loose file won
#   early    the loose file won again, so the archive loses whatever it is called
#   loose    the LATER name won
#   swapped  the names exchanged, and the winner followed the name - so it is
#            the alphabet and not which file happened to be written first
#
# The rule, then: a loose file beats a pk3; between two loose files the later
# name wins. Our materials are named df3_*, which beats every retail pk3 and
# loses to a mod a player deliberately named to sort after it. That last part is
# a choice and not an accident: a player who installs a sky mod should get the
# sky he installed, and every Quake mod ever written expects to win by being
# called zz-something.
#
# THE THIRD LINE USED TO SAY EARLIER. It was measured and it was true here and
# false on other hardware, because the answer came out of the file system rather
# than out of this engine: FS_ListFilteredFiles handed a directory's own order
# straight through and ScanAndLoadShaderFiles reads the list backwards. Each
# search path sorts its own files by name now - see FS_SortFileList - so two
# loose files in one directory have an order this engine chose. Which of a mod
# directory, a pk3 and a loose file wins is still the order of the search paths
# and is not touched by any of this.
if [ -n "${DF3_SMOKE_OVERRIDE:-}" ]; then
    mkdir -p "$RUN/pk3src/shaders" "$RUN/base/shaders"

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
        mv "$RUN/pk3src/shaders/mm_inpak.shader" "$RUN/base/shaders/mm_first.shader"
    elif [ "$DF3_SMOKE_OVERRIDE" = "swapped" ]; then
        # The control for the case above: the same two files, the names
        # exchanged. Without it "the later name wins" is indistinguishable from
        # "whichever one I happened to write first wins".
        mv "$RUN/pk3src/shaders/mm_inpak.shader" "$RUN/base/shaders/zz_first.shader"
    else
        python3 "$HERE/make_pk3.py" "$RUN/pk3src" "$RUN/pk3src/df3_override.pk3" >/dev/null
        mv "$RUN/pk3src/df3_override.pk3" "$RUN/base/df3_override.pk3"
    fi

    # The second definition: blue. Its name is the variable being tested.
    case "$DF3_SMOKE_OVERRIDE" in
        early|swapped) OVERRIDE_LOOSE=aa_override ;;
        *)             OVERRIDE_LOOSE=zz_override ;;
    esac
    cat > "$RUN/base/shaders/$OVERRIDE_LOOSE.shader" <<'EOS'
textures/df3/override
{
	{
		map $whiteimage
		rgbGen const ( 0 0 1 )
	}
}
EOS

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_override.bsp" \
        --shader textures/df3/override >/dev/null
fi

# A SKY THAT MOVES, on a path the engine has always had and this bench had never
# run.
#
# skyParms takes a cloud height, and a sky shader with stages draws them on a
# dome at that height: R_BuildCloudData builds the geometry and the ordinary
# stage iterator draws it, so tcMod animates it. Nothing here ever asked - the
# fixture sky is a box, and a box has no stages - so R_BuildCloudData ran every
# frame of every run and returned without building anything.
#
# Its own map rather than the shared one, because the sky in df3_room2 is what
# three other checks read to say which face is on screen and which way up, and
# half covering all six with a moving layer would answer those differently for
# no reason connected to what they ask.
if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_clouds.bsp" \
        --shader textures/df3/wide --sky textures/df3/skyclouds >/dev/null
fi

# A CURVED SURFACE, which this bench had never had one of.
#
# Every surface every fixture map carried was planar, so tr_curve.cpp, the patch
# stitching, the level-of-detail error fixing and the whole SF_GRID draw path
# had never executed. In an engine whose hills, arches, pipes and ramps are all
# patches, that is a large part of the renderer no picture here had been taken
# of - and it is why nobody noticed that r_subdivisions does nothing: there was
# nothing on the bench for it to do anything to.
if [ "${DF3_SMOKE_PATCH:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_patch.bsp" \
        --shader textures/df3/wide --patch >/dev/null
fi

# TWO curved surfaces sharing an edge, which is the only shape that reaches the
# code that closes the crack between them.
#
# The lane above has drawn a patch since the day it was written, and the note
# beside its CI step claims it made "the patch stitching" run. It did not.
# R_StitchPatches works on a PAIR: it walks one grid's edge looking for a vertex
# the other grid has and it does not, and with one patch in the map there is no
# other grid. R_TryStitchingPatch and all eight of its MAX_GRID_SIZE breaks had
# never executed on this bench at all.
#
# What the fixture has to arrange is in make_test_bsp.py beside PATCH2_X0: the
# same LoD group, an edge the two agree on to within a tenth of a unit, and a
# different subdivision along it.
if [ "${DF3_SMOKE_PATCHSTITCH:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_patchstitch.bsp" \
        --shader textures/df3/wide --patch2 >/dev/null
fi

# A planar face with more corners than the engine used to accept.
#
# It is not a broken map, which is why it is here and not in bad_bsp.sh: every
# field is in range, every index is inside the face's own vertices, and
# make_test_bsp.py --check validates it. What makes it interesting is that no
# compiler will ever write one - q3map2 subdivides a planar face at sixty-four
# corners, and across the 167 shipped maps of both games ninety-two sit at
# exactly sixty-four with none above. So this is the map that only a tool
# writing surfaces directly can produce, and that is a road this project
# intends to take (backlog GEO-07).
#
# Sixty-five is one past the old cap on purpose. A number far above it would
# pass this lane while a face of exactly sixty-five failed.
if [ "${DF3_SMOKE_BIGFACE:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_bigface.bsp" \
        --bigface 65 >/dev/null
fi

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
    mkdir -p "$RUN/base/scripts"

    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_nolimbs.ibi" \
        --set SET_DISMEMBERABLE=false >/dev/null

    # The script is hung on the CHARACTER, not on the world. Every set() in an
    # ICARUS script addresses the entity that owns it, so this said on
    # worldspawn is said about the world - which has no client and prints an
    # error rather than doing anything.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_limbs.bsp" \
        --npc df3 --npc df3story --npc roshtest \
        --npc df3scripted:::df3_nolimbs >/dev/null
fi

if [ "${DF3_SMOKE_SKINSHIFT:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_skin.bsp" \
        --npc df3 --npc df32 >/dev/null
    DF3_SMOKE_MAP=df3_skin
    export DF3_SMOKE_MAP

    # THE THING THAT MADE THE OFFSET IS GONE, and so is the offset.
    #
    # What this lane reproduced was a shift between two numbering spaces: a
    # character skin's index in the CS_CHARSKINS configstrings and its handle in
    # the renderer's skin table. The shift existed because something registered
    # skins BETWEEN R_Init and the map's own registrations, and that something
    # was the old interface's loading screen - ui/ingame.txt, the one menu set
    # loaded after the renderer is torn down and rebuilt for a map. The lane
    # wrote that file itself and pointed it at a loading screen with four skins
    # in it.
    #
    # There is no menu set any more and nothing else registers a skin in that
    # window, so on this bench and on a real install alike the two spaces now
    # start together. The renumbering loop in CG_RegisterGraphics that existed
    # to correct the shift is therefore never exercised - which is a thing to
    # decide about rather than a thing to leave, and it is written down as UI-58
    # rather than deleted on a guess.
    #
    # What is LEFT of the lane is the half that never depended on the interface:
    # two characters spawn before cgame does, and the engine says so. That is
    # worth keeping on its own - it is the precondition every skin check here
    # has, and a lane with nothing in either numbering space passes by having
    # nothing to disagree about.
fi

# DF3_SMOKE_MAP loads a different map instead of the fixture's.
#
# It only makes sense with DF3_SMOKE_EXTRA_BASE, and the pair is how a RETAIL map
# gets onto this bench: point the extra base at an unpacked copy in /tmp and name
# a map inside it. Nothing about it is committed and no lane sets it - a retail
# install is not redistributable - so the default run is unchanged and a machine
# with no copy of the game is unaffected.
#
# It forces DF3_SMOKE_PLAIN, and that is not laziness. Every picture assertion
# below is a statement about the fixture map - this many pixels of that colour at
# that place - and a real map satisfies none of them. What is left is what a real
# map is actually being asked: does it load, does the game library spawn its
# entities, do the scripts run, does the frame come out. Those are all in the log
# and in whether the run survives to +quit.
#
# It was worth building. The first two maps run through it - yavin1 out of Jedi
# Academy and kejim_post out of Outcast - found two defects nothing in this bench
# could reach, one of which stopped every ICARUS script in both games from
# loading at all on Linux. Neither map needs its textures for that: a map that
# loads with no texture in sight still answers whether the world parsed, whether
# the entities spawned, whether the scripts ran and whether a frame came out.
#
#   DF3_SMOKE_EXTRA_BASE=/tmp/retail/jka DF3_SMOKE_MAP=yavin1 \
#   DF3_SMOKE_DISPLAY=:70 tools/verify/smoke_headless.sh BUILD_DIR
if [ -n "${DF3_SMOKE_MAP:-}" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# Our own materials, out of the BUILD's base rather than out of the fixture -
# the same argument as the interface documents below: a lane should read the
# file the game reads. They go BESIDE the fixture's own .shader files, because
# the engine reads every one of them under shaders/.
#
# Before the no-materials switch below, not after it. Copied afterwards this
# would quietly put a material back into the one lane whose whole subject is an
# installation that has none.
# THE THREE GROUPS AN INSTALL LOSES. See the manifest block further down.
#
# DF3_SMOKE_MANIFEST=1 is a lane about an install that received some of what the
# build produced and not the rest, so it has to not receive them - and the place
# to not receive them is here, where they are handed over, rather than by
# deleting them again afterwards. Deleting afterwards was tried and is wrong for
# a reason worth writing down: the bench GENERATES its own test art into
# base/textures/df3, the same directory ours arrives in, so removing that
# directory takes the fixture's skies and materials with it and twenty checks
# fail for a reason that has nothing to do with this lane.
SHIP_BUILD_DATA=1
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    SHIP_BUILD_DATA=0
fi

if [ "$SHIP_BUILD_DATA" = "1" ] && [ -d "$BUILD/base/shaders" ]; then
    cp "$BUILD/base/shaders"/*.shader "$RUN/base/shaders/" 2>/dev/null || true
fi

# And the pictures those materials name, from the same place and for the same
# reason. A material that reaches the lane without its texture is a material
# that silently draws the default one, which looks like a material that was
# never found.
if [ "$SHIP_BUILD_DATA" = "1" ] && [ -d "$BUILD/base/textures" ]; then
    cp -r "$BUILD/base/textures/." "$RUN/base/textures/" 2>/dev/null || true
fi

# DF3_SMOKE_NO_SHADERS removes the material definitions, which used to be a
# fatal error three words long. An installation whose game data is in the wrong
# place hits exactly this, so the interesting question is whether the engine
# still starts and says something useful rather than whether it draws correctly.
if [ "${DF3_SMOKE_NO_SHADERS:-0}" = "1" ]; then
    rm -f "$RUN"/base/shaders/*.shader
    # Without materials there is no picture to assert, so the picture checks
    # step aside the same way they do for DF3_SMOKE_PLAIN. What is being tested
    # is that the engine starts, says what is missing and quits on its own -
    # which it could not do at all until now, because this was fatal.
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The lighting debug views ride on the physical-map fixture.
#
# Not a convenience: the views live inside the PBR branch of gen_frag, and the
# ordinary fixture room does not reach it. Photographed on the plain room, all
# twenty-two came back BYTE-IDENTICAL - which is what "the subsystem has nothing
# to do" looks like, and is indistinguishable from "the mode never arrived"
# unless something compares the frames to each other. The seven physical squares
# are lit, normal-mapped and reach the branch.
if [ "${DF3_SMOKE_DEBUGVIEWS:-0}" = "1" ]; then
    DF3_SMOKE_PHYS=1
    export DF3_SMOKE_PHYS
fi

# Every optional attachment at once.
#
# The pool that holds them is a fixed-size array, and its bound used to be an
# unparenthesised macro that meant twenty-nine in one place and thirty in
# another. Bloom and dynamic glow are each fine alone - nine images apiece - and
# together they overran it before the first frame, with ERR_FATAL. Nobody had
# ever switched both on, so nothing had ever asked the pool for more than about
# twenty, and the ceiling was reached by a combination rather than by a feature.
#
# So this lane turns on everything that costs an attachment and asks one
# question: does the engine reach a frame. The picture is blown out by the
# combination - bloom over a supersampled capture - which is why the colour
# checks step aside the way they do for DF3_SMOKE_PLAIN. What is under test is
# arithmetic in a header, not a shade.
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The clustered-light lane compares two frames of one scene and asks that they
# be the SAME, which is the one question a sky and a head-up display cannot be
# allowed anywhere near.
#
# Every other frame comparison in this file has a tolerance, because it is
# measuring a difference and only needs to know roughly how big. This one has
# none: clustering decides which lights a fragment bothers to test, and a light
# that fails the test contributes nothing, so a correct grid changes not one
# level of one pixel. A single differing pixel is a fragment that read the wrong
# cluster, and there is no threshold at which that is acceptable.
#
# Which is exactly why the sky has to go. Two runs of one binary disagree by
# about four per cent of the frame on a sky view - see the note over
# DF3_SMOKE_PLAIN - and a lane whose whole claim is "zero" cannot afford a
# background that answers "four per cent" on its own.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    DF3_SMOKE_PLAIN=1
    export DF3_SMOKE_PLAIN
fi

# The sound subsystem has never been started by this bench: every run so far has
# passed s_initsound 0, so a whole client subsystem - mixer, codecs, ambient sets,
# dynamic music - was outside everything it checks. SDL's dummy audio driver gives
# us a device that consumes samples and produces nothing, which is enough to run
# the code. The fixture deliberately has no sound/sound.txt, so this also exercises
# the missing-ambient-sets path.
SOUND_STEP=( +set s_initsound 0 )
if [ "${DF3_SMOKE_SOUND:-0}" = "1" ]; then
    SOUND_STEP=( +set s_initsound 1 )
    export SDL_AUDIODRIVER=dummy
fi

cp "$ENGINE" "$RUN/"
[ -n "$RENDERER" ] && cp "$RENDERER" "$RUN/"

# THE GAME LIBRARY GOES UNDER base/, which is where an install puts it and
# where the engine looks for it FIRST.
#
# The note that used to be here said base/ was "what a mod is". It is not:
# Sys_LoadDllFromPaths makes three passes - the mod directory, then BASEGAME,
# then the root - and BASEGAME is base/. A module at the root is found on the
# third pass, after two misses that get printed whenever anything else goes
# wrong and read as a broken install.
#
# It matters here rather than only in the packaging because this is the only
# place that proves it: every lane that loads a map loads this module, so if
# base/ were the wrong place the whole bench would say so at once.
mkdir -p "$RUN/base"
[ -f "$GAME" ] && cp "$GAME" "$RUN/base/"

if [ -n "$PAK" ]; then
    [ -f "$PAK" ] || { echo "no such shader pak: $PAK" >&2; exit 2; }
    cp "$PAK" "$RUN/base/shaders.pak"
else
    # THE COMPILED SHADERS ARE CACHED OUTSIDE THE RUN DIRECTORY, and that is
    # worth forty-five seconds of every lane.
    #
    # This compiles 614 variants. Measured on the bench machine: 45 s, every
    # time, and the run directory is thrown away afterwards - so a full check
    # run of fifty lanes spent thirty-eight minutes compiling the same shaders
    # from the same unchanged sources fifty times. That was two thirds of what
    # the lanes cost that were not the engine itself.
    #
    # shadergen build now skips the work when a hash of every GLSL file, the
    # manifest, the script and the compiler's version matches the stamp it left
    # last time, which turns the repeat from 45 s into 0.1 s. The cache lives
    # beside the BUILD rather than in the run directory, because the run
    # directory is deleted and the build is not; DF3_SMOKE_SPV moves it.
    #
    # It is a cache of a pure function of the sources, and the stamp is written
    # only after every variant has succeeded - but if it is ever suspected of
    # handing back something stale, delete the directory or add --force.
    SPV_DIR="${DF3_SMOKE_SPV:-$(dirname "$ENGINE")/shadergen-spv}"
    mkdir -p "$SPV_DIR"
    python3 "$HERE/../shadergen/shadergen.py" build --out "$SPV_DIR" >/dev/null
    python3 "$HERE/../shadergen/shadergen.py" pack --spv-dir "$SPV_DIR" \
        --out "$RUN/base/shaders.pak" >/dev/null
fi

# The interface documents, out of the BUILD's base rather than out of the
# fixture.
#
# The fixture carries what is made for tests; these are shipped assets, and a
# second copy under fixtures/base would drift from the first the day either is
# edited. Copying them means the lane loads the same file the game does, through
# the same file interface, out of the same search path.
if [ "$SHIP_BUILD_DATA" = "1" ] && [ -d "$BUILD/base/rml" ]; then
    cp -r "$BUILD/base/rml" "$RUN/base/rml"
fi

# And the data those documents are filled from - the campaign the tier hub
# reads - for the same reason again. It goes BESIDE the item tables this bench
# generates rather than over them: base/ext_data already holds a weapons.dat and
# an items.dat made a few lines above, and a directory copy would take them out.
if [ "$SHIP_BUILD_DATA" = "1" ] && [ -d "$BUILD/base/ext_data" ]; then
    mkdir -p "$RUN/base/ext_data"
    cp "$BUILD/base/ext_data"/*.txt "$RUN/base/ext_data/" 2>/dev/null || true
fi

# And the icon sheets the documents name, for the same reason. A style sheet
# that cannot open its image lays the page out perfectly and draws a plain
# rectangle into it - the texture handle is nought, the interface falls back to
# the renderer's white image, and every box comes out a solid tinted square.
# That is what this lane saw first, and it looks like a working screen.
if [ "$SHIP_BUILD_DATA" = "1" ] && [ -d "$BUILD/base/icons" ]; then
    cp -r "$BUILD/base/icons" "$RUN/base/icons"
fi

# The validation layer, if this machine has one. Enabled through the loader
# rather than by the engine, so that a plain release build is what gets tested.
#
# Two variables and not one. VK_LOADER_LAYERS_ENABLE is the current spelling and
# the loader has only honoured it since 1.3.234; VK_INSTANCE_LAYERS is the old
# one, deprecated and still obeyed everywhere. On a loader too old for the first
# there is no error and no layer - the run comes back silent, and silent is
# exactly what a clean run looks like. That is the shape of defect this bench
# keeps finding in itself, so it is worth the second line: a check that cannot
# fail loudly should at least not fail quietly.
VALIDATION=0
if [ -f /usr/share/vulkan/explicit_layer.d/VkLayer_khronos_validation.json ] &&
   [ "${DF3_SMOKE_NO_VALIDATION:-0}" != "1" ]; then
    VALIDATION=1
    export VK_LOADER_LAYERS_ENABLE='*validation*'
    export VK_INSTANCE_LAYERS='VK_LAYER_KHRONOS_validation'
fi

# THE DISPLAY IS OWNED, AND THE OWNING LIVES IN ONE FILE.
#
# Everything about how a number is claimed - the lock, clearing a server whose
# owner is gone, the search downwards, checking that the server that answers is
# ours and is the size we asked for - is in xvfb_own.sh, because it used to be
# in two files and the copy that had not learned the lock got its server killed
# by the copy that had. See the note at the top of that file; it cost a sweep.
. "$HERE/xvfb_own.sh"

df3_xvfb_own "$DISPLAY_NUM" "${DF3_SMOKE_SCREEN:-1280x720}" || exit 2

# Sixty frames is enough to be past everything that only happens once, and few
# enough that a software rasteriser running under the validation layer still
# finishes in under a minute. The engine quits itself, so a non-zero exit is a
# real failure and not the timeout it used to be.
#
# Every screenshot is followed by a wait, and that is not padding. screenshot_tga
# queues a render command; the file is written when the frame it was queued in
# completes. Without the wait the next commands run first, and adding the map
# step below turned the console screenshot into a picture of what came after it -
# a frame with the console shut and the renderer wiped, which duly failed the
# text check and looked like the font path breaking.
#
# Both games get the whole way. JK2 hard-codes "kyle" as the player model and
# its cgame turns a missing animation set into an error rather than a warning,
# so this used to be Jedi Academy only; the fixture now ships a generated
# skeleton and a kyle that hangs off it. See make_test_gla.py.
#
# Two maps, not one, and they have to have different names. Media is aged by a
# level counter that only moves when the map name changes, and both caches that
# use it - models here, sounds in snd_dma.cpp - evict at the end of every load.
# Loading the same map twice never moves the counter and never evicts, so the
# eviction pass would run on this bench without ever deleting anything. The
# second map is generated rather than committed: it is the same room.
#
# Then a savegame round trip. This is the regression harness phase 0 asked for
# and never got, and it earns its place immediately: until the serialisers were
# ported, saving wrote no Ghoul2 chunk at all and loading passed nullptr into a
# function that starts by dereferencing it, so "load" was a guaranteed crash and
# nothing here would have said so.
#
# How long to wait after a map change before the frame is worth looking at.
#
# "wait" counts frames, and frames keep ticking while a map loads - the command
# buffer is not held. So a wait placed after +map does not begin after the load,
# it overlaps it, and what is left over on the far side is however many frames
# the load did not use. That remainder is real time divided by frame time, and
# neither is fixed.
#
# Measured, twice, with a screenshot every ten frames after +map df3_room: the
# world first appeared at frame 80 in one run and at frame 60 in the other, and
# the first frame it appeared in was not yet the settled one (5667 lit pixels,
# then 5833, then 5832 for the rest of the run). The wait here was 80. It sat
# exactly on that edge, so the same command line drew the world in one run and
# a black screen in the next.
#
# Nothing said so. Every picture check steps aside under DF3_SMOKE_PLAIN, so a
# frame the engine never drew passed the run and went on to be compared against
# one that had - which is why the prepass stage reported thousands of changed
# pixels and pointed at the depth pre-pass, and why the fog stage said the floor
# was in the wrong place. One race, two accusations, neither of them true. The
# flat-colour gate further down is the other half of this fix.
#
# The same constant covers the screen wipe, which is the second thing here that
# is timed in milliseconds and waited for in frames. RE_ProcessDissolve runs for
# fDISSOLVE_SECONDS - 0.75 - measured with Sys_Milliseconds2, so how many frames
# it takes is a function of how fast the machine is drawing.
#
# The fog stage caught that the hard way. Its unfogged frame is checked for at
# least 2000 white pixels of floor and it had "+wait 90" in front of it, which
# put the screenshot inside the wipe. Measured with a screenshot every twenty
# frames after setviewpos: 1016 white pixels, 1156, 1160, 1654, 4824, 6090,
# 6573, 6873, 6853, 7002, 7022, 7022. The threshold falls between the fourth
# and the fifth sample. Run on its own the stage landed above it; run after
# twelve other stages it landed below, twice, and read as a rendering fault in
# a commit that had already been shown to produce a byte-identical binary.
#
# Two hundred is two and a half times the worst load measured, and by the same
# series the wipe is over by then with room to spare. It is not a proof - the
# only proof would be a fence the engine does not offer - but it is a margin
# with numbers behind it instead of a number that happened to work.
SETTLE=200

# THE BASE, ONCE - DF3_SMOKE_LEAN (BENCH-TIME, step 2).
#
# Every lane is this script, and until 23.09 every lane ran all of it: the
# console and its drawer, the animated model, the seam, the dissolve frozen
# halfway, the sky from four headings - about seventy seconds of a lane that
# alone takes a hundred and thirty, and then its own one or two checks on top.
# The sweep of 23.09 measured it: smokedglow 358 s, smoke itself 367. Ninety
# lanes ran the base ninety times, which was three of the four and a half hours
# the lanes cost laid end to end.
#
# The base is smoke's job and smokejo's (and the lanes that ARE the base on
# another build or another path: smokedebug, smokenoqueue, smokepak,
# internalpak, internalimages, smokesan). local.sh sets DF3_SMOKE_LEAN=1 for
# every other lane, and a lean lane skips these blocks, steps and checks
# together:
#
#   console   the console, its drawer and the pointer on it
#   md3       the animated model's three frames
#   seam      the seam across the model's normals
#   wipe      the dissolve frozen at 45 per cent - the map change stays, since
#             the lanes after it are on that map
#   sky       the sky from three more headings (the one straight shot stays)
#
# Nothing else moves: the maps are the same maps in the same order and every
# lane's own steps land where they did. What a lean lane no longer does is
# answer for the base. Run by hand, this script is the full run, as before.
#
# DF3_SMOKE_PLAIN already dropped the same blocks for its own reason (a plain
# run draws no sky and no interface), so base_block answers both.
LEAN="${DF3_SMOKE_LEAN:-0}"
base_block() {
    [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "$LEAN" != "1" ]
}

INMAP_STEP=( +wait 20 +map df3_room +wait $SETTLE
             +screenshot_tga df3_inmap +zone_details +wait 5 )

# EXCEPT ON A MAP SOMEBODY ELSE MADE, where the second map is the whole problem.
#
# Everything after this point runs "in a map", and the map it means is the
# fixture's - so the launch loads the named map, photographs it, and then loads
# df3_room over the top of it and does the rest there. For every lane that has
# ever used DF3_SMOKE_MAP that was right: what a retail map was being asked was
# whether it LOADS, and the answer is in the log before the second map arrives.
#
# It stops being right the moment a lane wants to photograph the retail map.
# The occlusion lane's retail half did, and took its frames of the fixture
# instead - the same white room the numbers already come from, with a retail
# install mounted behind it and nothing of it on screen.
#
# THE KEY IS THE INSTALL AND NOT THE MAP NAME, and the first version of this got
# that wrong in a way worth writing down. DF3_SMOKE_MAP names a map to load
# instead of the fixture's, and two lanes use it to load ANOTHER FIXTURE MAP -
# df3_skin and df3_script. Keyed on the name, the fixture stepped aside for them
# too: the skin lane lost its characters and this whole list, and reported that
# the skin map had no NPCs in it. What the fixture steps aside for is a retail
# INSTALL, and what says one is mounted is fs_cdpath.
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
#
# print() hands its text to CenterPrint, which holds it for three seconds of
# game time and then FADES it - so what the script leaves on the screen has
# exactly the shape tga_fade_sequence.py was written for two hours earlier: it
# appears, it fades, it ends. Ten frames a second apart span that comfortably
# wherever inside them it happens to fall, which is the lesson from the shield:
# aiming a screenshot at a moment computed from a log timestamp is a coin toss
# with extra steps.

# The light amplification goggles, which had never executed.
#
# Three overlays hang over the game - binoculars, the disruptor's scope and
# these - and not one of them was reachable from this bench: they need a zoom
# mode and a battery charge, and the fixture player has neither. So the path was
# guaranteed never to have run, which is the same shape as the weather code and
# the per-pixel light before it.
#
# Only the goggles are covered here, and that is deliberate. The other two are
# retail sprites at fixed 640x480 coordinates, and retail art is going away in
# the redesign - pinning its pixels now would be work with a known expiry date.
# The goggles are a RENDERER path: fullbright, plus a fog in the slot past the
# end of the map's own fogs, plus the frame cleared to that fog's colour. That
# survives any redesign.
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
    } > "$RUN/base/df3_goggles.cfg"

    INMAP_STEP+=( +exec df3_goggles.cfg +wait 140 )
fi


# Vertical sync changed while the game is running - the first rung of the ladder
# that replaces vid_restart. See the note in RE_BeginFrame.
#
# A CONFIG FILE AND NOT COMMAND-LINE GROUPS. Two spellings were tried first and
# both fail the same way, neither loudly.
#
# "+r_swapInterval 1" - a bare cvar name is a console command but not a
# command-line group - and "+set r_swapInterval 1" - Com_StartupVariable scans
# the command line for set commands and consumes them before the buffer runs.
# Either way a token goes missing and everything after it shifts by one. What
# that looks like is not an error: screenshot_tga executes without its name, so
# a file called shot<date>.tga appears where df3_sky_ft.tga should be, and then
# +quit is swallowed as somebody's argument and the engine draws frames forever.
#
# Three timeouts were raised before the two logs were compared side by side. The
# run had done all of its work in fifty seconds and then never stopped: 1495
# lines and a CL_Shutdown in the baseline against 47849 lines and no CL_Shutdown
# here. A SLOW RUN AND A BROKEN RUN LOOK IDENTICAL until you ask whether it
# finished rather than how long it took.
#
# Inside a config file the commands execute where they are written, which is
# what the cutscene-skip test already does. The value goes 0 -> 1 -> 0 so the
# run ends where it started and the frames after it stay comparable with every
# other lane's.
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
    } > "$RUN/base/df3_vsync.cfg"

    INMAP_STEP+=( +exec df3_vsync.cfg +wait 45 )
fi

# A KEY THAT REACHES THE ENGINE THROUGH SDL, which nothing in this bench has
# ever checked.
#
# Every other lane injects input ABOVE this layer: inspector_key hands the
# interface a key that never came from anywhere. That is the right tool for
# asking whether a screen responds, and it means the whole path from an SDL
# event to the engine acting on it could be wrong while every lane stayed green.
# The hole was written down before the move to SDL3 - "there is no lane for this
# and it should be written BEFORE the port" - and the port happened without it.
#
# in_pushkey puts the event into SDL'S OWN QUEUE, so it comes back out of
# SDL_PollEvent inside IN_ProcessEvents and everything after that runs for real:
# SDL's types, the translation table in sdl_input.cpp, Sys_QueEvent, the event
# loop, CL_KeyEvent. What it does not prove is that a physical keypress reaches
# SDL - that is SDL's half, it did not change in the port, and claiming it would
# be a lie.
#
# THE CONSOLE KEY IS THE OBSERVABLE, and the first version of this lane used a
# binding instead and could not work. A bound command is put on the command
# buffer - and this whole fixture IS one command buffer: every step of the run
# arrives as a +command, the last of them is +quit, and text appended by a
# keypress lands behind all of it. The command was queued, the log said so, and
# the engine quit before reaching it. That is a fact about the bench and not
# about the engine, and it is written down here because the next person to reach
# for a binding as an observable will lose the same hour.
#
# So: the console key, which CL_KeyDownEvent handles itself and immediately.
# in_pushkey prints the key catcher as it pushes, so the pair of lines before
# and after the backtick is the assertion - nothing was catching keys, a key
# went in through SDL, something is catching keys now. Pushed twice, because a
# run that ends with the console open would fail every check after this one.
# THE SETTINGS FILE SURVIVES BEING RENAMED - CFG-01.
#
# The file used to be called df3_ja.cfg or df3_jo.cfg and is config.cfg now. A
# rename with no migration is every player losing every setting and every key
# binding at once, silently, with a file of the old name still sitting next to a
# fresh empty one - and nothing in the engine would say a word about it.
#
# So this lane puts a settings file of the OLD name where a player's would be,
# with two real archived cvars in it and a line that prints, and asks for three
# things the log and
# the disk can answer between them: the engine said it renamed the file, the
# contents were executed under the new name, and after the run the new file is
# there with the cvar still in it and the old one gone.
#
# It also covers the OTHER half of CFG-01, which is not about the name at all:
# the write goes to config.cfg.new and is renamed over config.cfg, so that a run
# that dies half way through the write loses the write instead of the settings.
# A leftover .new after a clean exit means the rename did not happen.
#
# No retail data and no rendering, so it belongs in CI.
if [ "${DF3_SMOKE_CONFIG:-0}" = "1" ]; then
    case "${DF3_SMOKE_GAME:-ja}" in
        jo) LEGACY_CONFIG="df3_jo.cfg" ;;
        *)  LEGACY_CONFIG="df3_ja.cfg" ;;
    esac

    mkdir -p "$RUN/home/$HOME_DATA_NAME"
    {
        echo "// A settings file written by a build that spelled the name differently."
        echo "seta cl_yawspeed \"137\""
        echo "bind F9 \"echo df3-config-binding-survived\""
        echo "echo df3-config-was-executed"
    } > "$RUN/home/$HOME_DATA_NAME/$LEGACY_CONFIG"

    # Something archived has to change during the run, or Com_WriteConfiguration
    # decides there is nothing to write and the disk checks below would be
    # measuring a file the engine never touched. The exec of the migrated config
    # binds a key, which counts - but a lane must not depend on that reasoning
    # to be true, so it sets one of its own as well.
    #
    # REAL CVARS, NOT INVENTED ONES, and both away from their defaults. Both are
    # CVAR_ARCHIVE_ND, so a value equal to the default is deliberately NOT
    # written - which would make these checks pass on a file the engine wrote
    # without them in it. And check_console_vocab.py refuses a name nothing in
    # the tree declares, which is how the first version of this fixture, with a
    # made-up df3_smoke_written in it, was caught.
    {
        echo "seta cl_pitchspeed \"133\""
        echo "wait 10"
    } > "$RUN/base/df3_config.cfg"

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
    } > "$RUN/base/df3_sdlkey.cfg"

    INMAP_STEP+=( +exec df3_sdlkey.cfg +wait 60 )
fi

# The window resized while the game is running - the second rung.
#
# What it found on its first run, and it took four numbers rather than one: the
# window resizes and everything worked out FROM the window size does not follow,
# because vk_initialize computes all of it once, at a moment when the window and
# the render target are equal by construction.
#
#   gls.windowWidth       the floor the swapchain extent is clamped up to
#   vk.blitX0 / filter    where inside the window the picture lands
#   vk.xscale2D           640x480 interface coordinates into pixels
#   gls.captureWidth      what a screenshot is a picture of
#
# The last one is what this lane could see, and the others were found by
# following it. Quake3e - which this renderer descends from - keeps render size
# and window size deliberately separate so r_renderScale can draw small and blit
# big; we inherited the whole mechanism and then only ever ran it at startup.
#
# 800x600 and back, so the run ends at the geometry every other check is written
# against. r_mode -1 is the custom size; the modes below it are a fixed table.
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
    } > "$RUN/base/df3_resize.cfg"

    INMAP_STEP+=( +exec df3_resize.cfg +wait 90 )
fi

# Multisampling changed while the game is running - the third rung.
#
# The observable is the LOG rather than the picture, and that is a deliberate
# retreat. A sample-count change does show up in a frame - it is what smooths
# the staircase along a diagonal edge - but lavapipe's idea of how it resolves is
# its own, and a check written against those pixels would be measuring the
# software rasteriser rather than the renderer. What is being asserted here is
# that the setting REACHES the renderer and rebuilds what depends on it, which is
# the thing that used to need vid_restart.
#
# 0 and back to 4, so the run ends where every other lane's does.
# WHICH LANES HAVE A POOL, ANSWERED ONCE - BEN-71.
#
# This was two lists in two places and they were free to disagree: one here,
# deciding how coarsely the floor check buckets colours, and one four hundred
# lines below deciding which lanes get a pool built into their fixture at all.
# Two copies of one fact is the shape of defect DF3-Claude-Rules.md names three times, and
# it went off the way that shape always does - a neighbouring session gave the
# scene lane a coarse bucket, the two lists disagreed about what that meant, and
# every water lane went red for a reason none of them mentioned.
#
# They are not the same list, which is exactly why they needed naming rather
# than merging. LANE_HAS_POOL is "the fixture has a horizontal quad of water
# over the floor" and it decides what is BUILT. LANE_OVER_FLOOR is "something
# graded is drawn over the floor" - which a pool does, and so does a light beam,
# and so do the three water lanes that get their water by another route - and it
# decides how the floor is READ. Every pool lane is an over-floor lane; the
# reverse is not true, and the old pair of lists said so only by accident.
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
#
# "The NPC_spawner does not spawn" was in the open list for days - no skin, no
# character in frame, no error either - and there was no way to ask the game
# what it thought existed until the game-command wire was proved. There is now:
# entitylist is in the game's own svcmds table, CMD_NONE, one line per live
# entity with the classname on it.
#
# It spawns. Both of them, plus their NPC_goal entities:
#
#   0:ET_PLAYER   player
#   1:ET_GENERAL  info_player_deathmatch
#   2:ET_PLAYER   NPC
#   3:ET_GENERAL  lightsaber
#   4:ET_PLAYER   NPC
#   5:ET_GENERAL  NPC_goal
#   6:ET_GENERAL  NPC_goal
#
# So the entry was wrong and the lane was already doing its job - the offset it
# was written to reproduce is in the log of the same run, skin 1 at handle 5 and
# skin 2 at handle 6, the same four the report from real hardware gave.
#
# The count stays as a CHECK rather than going away with the question, and that
# is the point of keeping it. This lane's whole value is that two characters
# exist BEFORE cgame does; if they ever stop spawning it goes back to measuring
# nothing at all, silently, exactly as it appeared to be doing here.
if [ "${DF3_SMOKE_SKINSHIFT:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "entitylist"
        echo "wait 10"
    } > "$RUN/base/df3_ents.cfg"

    # PREPENDED, not appended, and the first attempt got this wrong. INMAP_STEP
    # begins by loading df3_room; the skin map is the one the main command line
    # loads, before INMAP_STEP runs at all. An entitylist on the end of
    # INMAP_STEP is an entitylist of the WRONG MAP, and it duly came back with
    # three entities and no NPC - which looks exactly like the defect being
    # chased and is not it.
    INMAP_STEP=( +exec df3_ents.cfg +wait 30 "${INMAP_STEP[@]}" )
fi

# Texture settings changed while the game runs - the TEXTURES rung.
#
# A different KIND of rung from the three before it. Vertical sync, the window
# size, the sample count and dynamic glow all change the shape of the render
# target; these do not. r_picmip, r_texturebits, compression and r_intensity are
# applied when a texture is UPLOADED, and nothing keeps the original bytes, so
# the answer is not to rebuild the pipelines - it is to read every file-backed
# texture from disk again. R_ReloadImages does that in place, through the same
# replace-an-image machinery that was built to stop a crash when a cinematic
# changed size mid-level.
#
# THE OBSERVABLE IS A NUMBER AND IT IS EXACT: imagelist prints every image's
# upload dimensions, and picmip is a shift on exactly those. A sky face is 64 by
# 64, so r_picmip 1 makes it 32 by 32.
#
# The sky and not the wide texture, and that took a run to learn. The obvious
# choice was textures/df3/wide, 4096 by 64, the biggest thing in the fixture -
# and it is declared nopicmip, on purpose, because the lane that proves the 4096
# texture ceiling is gone would fail the moment a picmip setting halved it. The
# fixture said so in a comment above the shader and the first version of this
# lane measured it anyway.
#
# So the wide texture is the CONTROL now, which is a better lane than the one
# intended: the sky says picmip is applied, and the wide texture says nopicmip
# is still honoured. A reload that ignored the flag would pass the first check
# and fail the second.
#
# A picture would not do for either. picmip on a flat colour changes nothing a
# pixel check can see, and most of this fixture is flat colours by design.
#
# Three imagelists: before, with picmip 1, and after it goes back to 0. The
# third is what says the reload is not one-way - a rung that can only make
# things worse is not a rung.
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
        #
        # Anisotropic filtering is what a texture looks like when the view is
        # OBLIQUE to it - the footprint of a pixel on the surface is long and
        # thin, and a filter that samples a square either blurs along the long
        # axis or aliases along the short one. A flat colour cannot show that
        # and neither can a texture seen face-on. This room's floor is
        # textures/df3/wide, 4096 by 64, and the camera looks down it.
        #
        # The filter mode is NOT set here, and that is measured rather than
        # assumed: this engine ships GL_LINEAR_MIPMAP_LINEAR, so the run is
        # already trilinear and setting it again produces no change and no line.
        # It matters because vk_find_sampler switches anisotropy off whenever
        # the mipmap mode is nearest - under GL_LINEAR_MIPMAP_NEAREST the whole
        # setting is inert by construction, which is the last pair of lines
        # below.
        # TWO MORE ON THE TEXTURES RUNG, and one of them is the first setting on
        # that rung this bench can photograph.
        #
        # r_colorMipLevels tints each GENERATED mip level as it is built, which
        # is a diagnostic for "which level is this surface actually sampling".
        # Every other setting on this rung changes a texture in a way a flat
        # colour cannot show, and the comment at the head of this lane says so;
        # this one paints, and this room's floor is 4096 by 64 running away from
        # the camera, so several levels are on screen at once.
        #
        # r_simpleMipMaps chooses the filter the levels are built with and is
        # back to the log: a box filter and a wider one differ by a few levels
        # on a texture that is mostly one colour.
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
        #
        # r_surfaceSprites was latched and never needed to be: every read of it
        # is inside a frame, and the one thing that has to happen when it
        # changes - emptying the sprite group list - has been in RE_BeginFrame
        # since before this ladder existed. A video restart was being charged
        # for a value re-read fifty times a second.
        #
        # The observable is the line and nothing else, and that is not a
        # retreat that could be avoided: no surface in this fixture bears a
        # sprite stage, so grass on and grass off are the same frame here. The
        # three states are distinguishable in words, which is what there is.
        echo "set r_surfaceSprites 0"
        echo "wait 20"
        echo "set r_surfaceSprites 2"
        echo "wait 20"
        echo "set r_surfaceSprites 1"
        echo "wait 20"

        # THE FILTER MODE FIRST, and the order is the whole strength of what
        # follows.
        #
        # r_textureMode has been unlatched since before this ladder existed and
        # takes the same path - vk_destroy_samplers, then every descriptor
        # re-pointed - so the two defects that path was carrying were reachable
        # from a shipping setting all along and nobody had ever pulled it here.
        #
        # It goes first so that the anisotropy changes below are the ONLY reason
        # left to rebuild anything. Run the other way round, the first of them
        # inherited a rebuild it had not earned, and a build that ignored
        # anisotropy entirely printed exactly the same lines - measured, by
        # mutating that term and watching this lane pass.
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
    } > "$RUN/base/df3_picmip.cfg"

    # The append is NOT here. textures/df3/wide belongs to the second room, and
    # the second room is loaded further down this file - so a step added at this
    # point runs before the texture it measures exists. The first run of this
    # lane duly listed three imagelists that had no wide texture in them at all.
    # See the append after the fog block.
fi

# Dynamic glow changed while the game runs, and it finishes the TARGETS rung.
#
# Same shape as the multisample lane below and the same reason it cannot be the
# cheap path: vk.dglowActive decides whether a family of attachments exists -
# the extract target, its multisample twin and the whole blur chain - and
# therefore whether the render passes naming them and the pipelines built
# against those passes exist. All three have to be rebuilt.
#
# The observable is the renderer's own line, "dynamic glow: on" / "off",
# printed once per initialisation, exactly like "MSAA: this device allows ...". A
# picture cannot carry this on the bench: the fixture has no glow-marked
# surfaces, so the effect is a black extract blurred into nothing, which is what
# it also looks like when the setting never arrived.
#
# On and then back to off, so the run ends where every other lane's does.
if [ "${DF3_SMOKE_DGLOW:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_DynamicGlow 1"
        echo "wait 20"
        echo "screenshot_tga df3_dglow_on"
        echo "wait 5"
        echo "set r_DynamicGlow 0"
        echo "wait 20"
        echo "screenshot_tga df3_dglow_off"
        echo "wait 5"
    } > "$RUN/base/df3_dglow.cfg"

    INMAP_STEP+=( +exec df3_dglow.cfg +wait 70 )
fi

# Bloom switched on and off in a running game, which used to cost a video
# restart.
#
# The same rung as dynamic glow above and for the same reason: r_bloom decides
# whether the extract target and the blur chain exist, and therefore whether the
# render passes naming them and the pipelines built against those passes exist.
# It was latched, so turning a blur on destroyed the device, re-uploaded every
# texture and reloaded the level.
#
# The observable is the renderer's own line, printed once per initialisation.
# A picture would be better and cannot be had here: the fixture is lit flat and
# well under one, so nothing in it crosses the extract threshold and the blur
# chain is a black image blurred into nothing - which is what it also looks like
# when the setting never arrived. The threshold is moved as well, to a value the
# fixture DOES cross, so the second half of the lane is a picture after all.
#
# On, then a threshold that catches something, then back to off, so the run ends
# where every other lane's does.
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
        #
        # MEASURED, one lane run photographing this view at six intensities.
        # "unsaturated" is the share of the check's own box between 20 and 250:
        #
        #                      mid    corner   unsaturated   off -> this
        #     r_bloom 0     223.43    223.00        1.0000        -
        #     intensity 0   224.42    224.00        1.0000        -
        #     0.005         224.42    224.00        1.0000        -
        #     0.02          225.42    225.00        1.0000     -1.99
        #     0.1           233.30    233.00        0.9999     -9.87
        #     2             255.00    255.00        0.0000    -31.57
        #
        # At two, NOT ONE PIXEL of the box is between 20 and 250. The check
        # below compared an unbloomed 223.43 against a clamped 255 and said
        # "brighter", which it would say of anything that whitens the frame.
        # That is the goggles failure the margin census was written to find,
        # arriving from the other side: there a quarter of the box was
        # saturated, here all of it.
        #
        # AND THE STATED REASON FOR THE BOX WAS NOT TRUE OF THE PICTURE. The
        # comment on the check says the middle is measured "because the head-up
        # display is in the corners and does not go through the blur" - and at
        # two the corner moved 32.00 levels against the middle's 31.57.
        #
        # 0.1 is the largest measured value that leaves the box in range, and it
        # buys the most movement while it is there: 9.87 levels against 1.99 at
        # 0.02. Both bounds below are derived from this row.
        #
        # ONE THING MEASURED AND NOT ACTED ON, written down so the next reader
        # does not have to find it again: intensity 0 is not the same picture as
        # r_bloom 0 - 224.42 against 223.43, and 0.005 gives the same 224.42, so
        # something in the chain contributes about a level whatever the
        # multiplier says. One level is close enough to the noise floor that it
        # is a lead and not a finding, and a check built on it would be a check
        # built on rounding.
        echo "set r_bloom_intensity 0.1"
        echo "wait 20"
        echo "screenshot_tga df3_bloom_on"
        echo "wait 5"
        echo "set r_bloom 0"
        echo "wait 20"
        echo "wait 5"
    } > "$RUN/base/df3_bloom.cfg"

    INMAP_STEP+=( +exec df3_bloom.cfg +wait 90 )
fi

# The scene's own attachments, switched in a running game.
#
# r_refraction and r_softParticles were latched; r_liquids never was, and that
# was the worse of the two states - turning liquids on in a session that started
# without them gave water with no body, because the copy the liquid shader
# refracts and measures its thickness against had never been made. That was
# written down in the cvar's own description rather than fixed. It is fixed now
# and the description says what the setting does again.
#
# The fixture has a pool, so this lane has a picture as well as a line: liquids
# off and liquids on cannot be the same frame. The camera is where the map lane
# leaves it, which is looking at the water.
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
    } > "$RUN/base/df3_scene.cfg"

    INMAP_STEP+=( +exec df3_scene.cfg +wait 140 )
fi

# The same scene twice, with the fade off and on.
#
# r_softParticles itself is latched - it decides whether the depth attachment
# can be read at all, and that is settled when the attachment is created - so
# the lever this lane pulls is r_softParticleScale, which is the fade distance
# and turns the effect off at zero. That keeps both halves inside one run and
# one map load, which is what makes the two pictures comparable at all.
#
# The off shot first, so that a run which dies halfway leaves the picture that
# proves the fixture is right rather than the one that proves the feature is.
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
    } > "$RUN/base/df3_soft.cfg"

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
        echo "screenshot_tga df3_cluster_off"
        echo "wait 10"
        echo "set r_clusteredLights 1"
        echo "wait 20"
        echo "screenshot_tga df3_cluster_on"
        echo "wait 10"
        echo "set r_headlight 0"
        echo "wait 20"
        echo "screenshot_tga df3_cluster_dark"
        echo "wait 10"
        echo "set r_headlight 1"
        echo "wait 10"
    } > "$RUN/base/df3_cluster.cfg"

    INMAP_STEP+=( +exec df3_cluster.cfg +wait 120 )
fi

# THE FRAME PROFILE, ASKED TWICE: once with the switch off and once with it on.
#
# The off half is the control and it is the half that would be forgotten. A
# profiler that ignores com_profile entirely prints exactly the same plausible
# table as one that obeys it, and every check on the numbers passes either way.
# Off, profiledump has to say it has nothing.
#
# The dump is separated from the switch by a long wait on purpose: percentiles
# over four frames are not percentiles, and the lane asks for at least sixty.
if [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "profiledump"
        echo "wait 10"
        # A MARKER THE LOG ACTUALLY CONTAINS.
        #
        # The split below was cut at the line "set com_profile 1" on the
        # assumption that a config file's commands are echoed. They are not, so
        # the pattern never matched, sed printed the whole log, and the control
        # half was reading the table from AFTER the switch - reporting that the
        # profiler collects with its cvar off, on a build where it does not.
        # It failed that way from the first run and was missed because the
        # summary line it printed did not contain the word being grepped for.
        echo "echo DF3_PROFILE_SWITCH_ON"
        echo "set com_profile 1"
        echo "wait 200"
        echo "profiledump"
        echo "wait 10"
        echo "set com_profile 0"
        echo "wait 10"
    } > "$RUN/base/df3_profile.cfg"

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
        #
        # Both shots above vary the KEY - what average the exposure aims at -
        # and that proves the arithmetic runs. It does not prove the measurement
        # follows the picture, which is the whole point of an adapting eye, and
        # for a long time nothing checked it: this fixture is a bright white
        # room, the exposure sits on its lower clamp, and a check that only sees
        # a value on its clamp is satisfied by a constant.
        #
        # r_fastsky changes what fills the top half of the frame without
        # touching the floor, so the floor is the same surface in both shots and
        # the only thing that can move it is the exposure. Measured with a probe
        # on the readback itself, in the renderer's own units:
        #
        #   sky drawn      frame measured 0.8262   exposure -> 0.250
        #   sky skipped    frame measured 0.3062   exposure -> 0.588
        #
        # Long waits, because the adaptation is deliberately slow - a few
        # seconds - and it runs on REAL time rather than frames, so this is a
        # duration only because the whole bench runs at a fixed com_maxfps.
        # THE CONTROL FIRST, with the eye switched off. Same two scenes, same
        # two shots. If the floor moves here as well then r_fastsky is doing
        # something to the floor and the pair below would be measuring that
        # instead - which is the difference between "the eye adapted" and "the
        # picture changed", and no amount of staring at one pair can tell them
        # apart.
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
        #
        # This line said `set r_toneMap 0`, under a comment saying it was
        # putting the curve back "so every shared check in this file that
        # follows sees the picture it was written against". The default of
        # r_toneMap is TWO. So on this lane, and only on this lane, every shared
        # check after this block - the crosshair, the debug view, the animated
        # model, both seams, the dissolve and the four sky faces - measured a
        # frame drawn with NO TONE CURVE AT ALL, and the ones that ask --light
        # then inverted it through ACES: a curve the frame had never been
        # through. Both halves wrong, from one line.
        #
        # HOW IT WAS FOUND, and it was arithmetic rather than looking. The
        # margin ranking (tools/ci/margins.py) put
        # tga_max_step/df3_seam1/range/light at 95.7412 on six lanes and
        # 508.753 on this one:
        #
        #     six lanes      levels 211..230   through ACES   span  95.7
        #     smoketonemap   levels 196..248   through ACES   span 508.8
        #     smoketonemap   levels 196..248   through Hable  span 1561.9
        #     smoketonemap   levels 196..248   through NONE   span  98.3
        #
        # 98.3 against 95.7 is the same model, the same light, the same answer.
        #
        # reset rather than `set r_toneMap 2`: the hole was a hard-coded value
        # that had stopped matching the default, and a second hard-coded value
        # is that same bet placed again.
        #
        # AND THE TREE ALREADY KNEW THE RULE. Two other blocks say `reset
        # r_toneMap`, and one of them says why in as many words: "And the curve,
        # which the stepper checks above walked to nought. Every picture after
        # this in the run is taken through it." This block was the only one that
        # did otherwise.
        echo "reset r_toneMap"
        echo "wait 10"

        # THE CONTROL THE BLOCK NEVER HAD, and without it the line above is a
        # claim nobody checks. The same view as df3_inmap, which was taken
        # BEFORE this block from the same place: if the block has put everything
        # back, the two frames are the same picture.
        #
        # Measured both ways:
        #
        #     reset r_toneMap    identical, 0 differences at a threshold of 1
        #     set r_toneMap 0    905116 of 921600 pixels differ - 98.2% of the
        #                        frame
        echo "screenshot_tga df3_tone_restored"
        echo "wait 10"
    } > "$RUN/base/df3_tone.cfg"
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
        #
        # Two frames one cvar apart, and the cvar is the LIGHT rather than the
        # debug view: it is the difference between "something was drawn in the
        # corner" and "what was drawn is this light's depth of this geometry",
        # and only the second of those is a shadow map.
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
        #
        # The camera drops to four units above the floor and looks the same way.
        # The canopy hangs at z 16 and starts forty-eight units ahead, which
        # from down here is fifty-eight degrees up - well outside the frustum -
        # while the floor it shadows is still in the middle of the frame. So the
        # only thing that decides whether the shadow is still there is whether
        # the caster list is built from the light or from the camera.
        #
        # This is SHD-09 in one screenshot, and until it was fixed the shadow
        # disappeared here.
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
        #
        # The third clause below asks that going back to 1024 comes back to the
        # picture 1024 drew, and a difference of a few pixels between two frames
        # of the same state would make that clause a measurement of the
        # rasteriser rather than of the rung. So the same frame is taken again
        # with nothing touched in between and the same question asked of it
        # first: whatever tolerance the return is allowed, this is what says
        # what the tolerance is FOR.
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
        #
        # Two frames, one cvar apart. The lamp reaches a thousand units and the
        # floor it lights is about six hundred away - six tenths of the way out -
        # and the two curves disagree enormously there by construction: the id
        # Tech 3 one keeps 1 - d^2/r^2 and the inverse square keeps about a
        # twentieth of that. So the second frame has to be much darker, and if it
        # is not then the mode is not reaching the shader.
        #
        # Both lighting paths read this number from the same place - see
        # common/attenuation.glsl - so this also says the summed-lights path is
        # asking the shared function rather than keeping a formula of its own.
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
    } > "$RUN/base/df3_shadowmap.cfg"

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
    } > "$RUN/base/df3_beam.cfg"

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
        #
        # What this lane wants to say is "the water travels down the face", and
        # a difference between two frames says that only if the two frames agree
        # about everything else. They do not by default: the fixture's own
        # interface moves and the frame counter is not the clock. So the same
        # measurement is taken twice - once with the field stood still and once
        # with it running - and the still pair has to come back identical.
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
        #
        # Everything above passes on a fall drawn by the STILL-water branch: it
        # is still not what the old path drew, it still animates, it still stops
        # when the clock stops. Measured by mutation - forcing the branch off
        # left the lane green, which meant four checks and no statement about the
        # feature they were written for.
        #
        # Foam is the difference that cannot be argued with. Still water froths
        # where the body is thin, and thin is measured against this number; at
        # four thousand every part of the fixture is thinner than that, so the
        # still branch paints the whole face white. The fall branch has no
        # thickness and no foam and does not move at all.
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
    } > "$RUN/base/df3_fall.cfg"

    INMAP_STEP+=( +exec df3_fall.cfg +wait 200 )
fi

if [ "${DF3_SMOKE_WATERSTAGES:-0}" = "1" ]; then
    {
        echo "wait 5"
        echo "set r_liquidWaveSpeed 0"
        # And the scene reflection off, for the whole of the sequence below.
        #
        # Every pair here is one cvar apart and every one of them is about the
        # WAVE FIELD or the body under it. A screen-space reflection is about
        # neither: it replaces the sky term with whatever the march finds, and
        # what it finds in this room is a wall painted one flat grey - so the
        # roughness of the surface came back half what it was, correctly, and
        # measured the wall instead of the water. The reflection has its own pair
        # at the end of this file.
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
    } > "$RUN/base/df3_layers.cfg"

    INMAP_STEP+=( +exec df3_layers.cfg +wait 120 )
fi

if [ "${DF3_SMOKE_WATER:-0}" = "1" ]; then
    {
        echo "wait 5"
        # The waves stand still for the whole sequence, and this was not here
        # until a mutation said it had to be.
        #
        # Every pair below is meant to differ by ONE cvar. The waves move on the
        # clock, so two shots thirty frames apart differ by the waves as well -
        # which is invisible while the effect being measured is large, and fatal
        # once it is not. The caustic web was being read against a moving
        # surface: turning the web off in both frames still left thousands of
        # pixels changed, and the check passed. Frozen, the field is still a
        # field - it varies across the pool, it just does not travel - and a
        # difference between two frames is the cvar that changed.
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
        #
        # This used to put the speed back to 1 here, and it was wrong in a way
        # that only showed when the water got better. Everything after this step
        # compares two frames of a scene the pool is in - the crosshair pair
        # among them - and a moving surface is a difference in every one of them.
        #
        # It never mattered while the field was four smooth sines: the pool
        # contributed a few hundred pixels between two frames. The field is baked
        # ocean tiles now and carries real fine detail, so the same two frames
        # differ by fifteen thousand, and the crosshair check - which allows four
        # thousand six hundred - failed with a message about the crosshair being
        # the wrong shape. It was not; the water behind it had moved.
        #
        # The waterfall lane already froze its surface for exactly this reason
        # and said so. This is the same note, learnt twice.
        echo "set r_liquidWaveSpeed 0"
        echo "wait 10"
    } > "$RUN/base/df3_liquid.cfg"

    INMAP_STEP+=( +exec df3_liquid.cfg +wait 230 )
fi

# What the water reflects, which until now was a number in a uniform.
#
# The complaint that started this was a river that came out white. Along one the
# view is grazing almost everywhere, Fresnel is therefore near one, and
# mix( body, sky, fresnel ) resolves to sky - so whatever sky is, the surface IS
# that. It was vec3( 0.55, 0.68, 0.85 ), and a river is not a sheet of pale blue.
#
# Two shots of one still pool under a sky whose six faces are six different
# strong colours, and the difference between them is one cvar.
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
    } > "$RUN/base/df3_liquid_sky.cfg"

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
    } > "$RUN/base/df3_liquid_mirror.cfg"

    INMAP_STEP+=( +exec df3_liquid_mirror.cfg +wait 120 )
fi

# Rain, which is a subsystem nobody here has ever run.
#
# tr_WorldEffects.cpp is 2080 lines of retail weather - particle clouds, wind
# zones, an outside/inside cache built from CM_PointContents - and not one line
# of it has been executed by this bench or, as far as anything shows, by anyone
# since 2003. That is the reason this lane exists before any work on weather:
# the first question is not "is it good", it is "does it draw".
#
# Three shots and a number. The number is r_we stats, which reports clouds,
# particles alive and particles drawn on the last frame - because a picture
# cannot tell "nothing spawned" from "spawned and drawn with no texture" from
# "spawned behind the camera", and those are three different defects.
if [ "${DF3_SMOKE_WEATHER:-0}" = "1" ]; then
    python3 "$HERE/make_test_material.py" --rain "$RUN/base/gfx/world" >/dev/null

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
    } > "$RUN/base/df3_weather.cfg"

    INMAP_STEP+=( +exec df3_weather.cfg +wait 160 )
fi

# AMBIENT OCCLUSION, and the term on its own before the picture it goes into.
#
# The room is the default one, and it is the right room: a box has an inner
# corner everywhere its floor meets a wall, which is exactly where a visibility
# integral has something to say, and its walls are flat, which is exactly where
# it must say ONE.
#
# THE ONE NUMBER THIS RESTS ON is that an unoccluded surface gives exactly one
# at any orientation. It is what catches every mistake this technique invites -
# a normal that disagrees with the depth, a slice weight left out, a horizon
# clamped on the wrong side - each of which draws a perfectly convincing picture
# with dark corners and a floor that is quietly nine tenths lit.
# THE SAME TERM ON A MAP SOMEBODY SHIPPED, and it is a LOOK rather than a check.
#
# What follows this block asserts numbers about a room this file built, and
# those numbers are the right instrument for the maths - "an unoccluded surface
# reads one" needs a surface that is KNOWN to be unoccluded, and on a real map
# there is no such surface to name: everything has something standing near it.
#
# What a real map has instead is everything the fixture does not: doorways,
# pillars, crates, stairs, a ceiling, geometry at every scale at once, and a
# scene whose author had an opinion about how it should look. That is the
# question this half asks, and it is the question the numbers cannot: does the
# term LOOK like the room.
#
# It runs nowhere automatically. The assets are not redistributable and are not
# in this tree, so this is reached by naming a map and a search path by hand -
# and the frames it leaves behind are for a person to open.
#
#   DF3_SMOKE_CDPATH=/root/retailfs/jka DF3_SMOKE_MAP=yavin1 DF3_SMOKE_AO=1 \
#   DF3_SMOKE_KEEP_RUN=1 DF3_SMOKE_DISPLAY=:70 \
#   tools/verify/smoke_headless.sh BUILD_DIR
#
# No setviewpos anywhere in it. Where the player starts on a real map is a place
# its author chose to be looked at from, which is a better viewpoint than any
# coordinate this file could invent, and a coordinate invented here would be
# inside a wall on the next map.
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
    } > "$RUN/base/df3_ao.cfg"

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
        #
        # THE RADIUS IS SET HERE AND NOT LEFT AT ITS DEFAULT, and that is not
        # tidiness. The default is a quarter of a metre - about seven units at
        # this game's scale - which is a CONTACT radius: at the far wall, four
        # hundred units off, it is a band two pixels deep, and a lane measuring
        # it would be measuring the projection rather than the term. Twenty-four
        # is a little under a metre, and it is the bench's number, not the
        # game's: what the default should be is a matter of taste and this file
        # has no business holding an opinion about it.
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
        #
        # Occlusion at a world point does not depend on where the camera is
        # pointing: turn on the spot and the geometry, the distances and the
        # view ray at that point are all what they were. So the corner that was
        # in the middle of the frame has to read the same when it is out at the
        # side - and everything about the slice geometry that is measured
        # against the SCREEN rather than against the view ray breaks exactly
        # that, and breaks it nowhere else. Both terms are invisible at the
        # centre of the frame by construction.
        #
        # Eighteen degrees, which walks the left seam from 0.28 of the width out
        # to 0.08. Not further: past that the seam leaves through the side.
        echo "setviewpos 0 -180 -15 72"
        echo "wait 30"
        echo "screenshot_tga df3_ao_turned"
        echo "wait 10"
        echo "setviewpos 0 -180 -15 90"
        echo "wait 30"

        # THE SAME CORNER, COMPUTED AT THE SIZE OF THE FRAME.
        #
        # The term is worked out at half the width and half the height by
        # default and stretched back out, on the reasoning that occlusion is a
        # low-frequency quantity: it is an integral over a hemisphere and what
        # it varies with is the shape of the room rather than the detail on its
        # walls. That is a claim, and this shot is what tests it - the same
        # geometry from the same place with one number changed, so the two
        # frames can be subtracted.
        #
        # It is also the only thing that has ever moved r_aoHalf, which is on
        # the TARGETS rung: the attachments, the render pass and the pipelines
        # are destroyed and made again at the new size while the game runs.
        # Forty frames rather than twenty on each side of it for that reason.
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
        #
        # r_aoAmount is a MIX and not a second switch, and this is the whole of
        # that claim: at nought the shader mixes the term all the way back to
        # one, so the multiply is by one and the frame has to be the frame with
        # the feature off - to the byte, not nearly. Scaled instead of mixed it
        # would be a frame multiplied by nought, which is a black screen and
        # would be noticed; mixed the wrong way round it is a frame that never
        # changes, which would not.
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
    } > "$RUN/base/df3_ao.cfg"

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
    } > "$RUN/base/df3_msaa.cfg"

    INMAP_STEP+=( +exec df3_msaa.cfg +wait 70 )
fi

# Does a console command reach the GAME at all?
#
# This is not a question about a feature, it is a question about a wire, and it
# has been open since a report that neither exitview nor use did anything on a
# live cutscene - with cheats on, in_camera true and no "Unknown command" in the
# log either. Three possible answers and no way to tell them apart: the command
# never got to ConsoleCommand(), or it got there and the handler declined, or it
# ran and did nothing visible.
#
# Nothing on this bench could say which. Every command the harness sends is
# either a cvar or a command the ENGINE registers - map, screenshot_tga, wait,
# imagelist - and all of those are found by Cmd_ExecuteString before it ever
# reaches the game. The game's own table has never been consulted here once.
#
# entitylist is the probe: it is in the game's svcmds table, it is CMD_NONE so
# no cheat gates it, and it prints a line per live entity with a type name in
# it. If ET_PLAYER comes back, the wire is good and the cutscene problem is
# somewhere else entirely. If it does not, the wire is the problem, and every
# other command in that table is unreachable too.
#
# exitview goes in the same file, after it, because it is the command that
# started this and it is also CMD_NONE. It does nothing outside a cinematic -
# no cinematic here - so it cannot be checked by its effect. What it CAN do is
# say "Unknown command", and the absence of that is worth asserting on its own:
# a command that is not unknown is a command the game claimed.
# The player's blob shadow, which this bench has never drawn once.
#
# Found by reading a warning rather than by looking for it: nine hundred lines of
# "RE_AddPolyToScene: NULL poly shader" per run, traced with a conditional
# breakpoint to CG_PlayerShadow. cgs.media.shadowMarkShader is
# RegisterShader("markShadow"), that returns zero for a shader that is not
# there, and this fixture has never had one. So every frame of every lane has
# been asking the renderer to draw a shadow with no material and being told no.
#
# The shader is written HERE and not into the committed fixture on purpose.
# Every other lane measures frames that a dark blob under the player would
# change - the floor checks count white pixels and take their centroid - and a
# coverage gap is not worth paying for with a fixture that all the other lanes
# have to be re-measured against. One extra .shader file, in one lane, and the
# scan in R_InitShaders picks it up because it lists the directory.
#
# Flat magenta rather than a blob texture, and GL_ONE GL_ZERO rather than the
# multiply a real shadow uses: the mark arrives with vertex colour 1,1,1 and an
# alpha that varies with the player's height above the floor, and a check that
# has to allow for that alpha is a check that cannot be an equality. What is
# being asserted is that the POLYGON ARRIVES AND IS DRAWN, which is the thing
# that has never happened, not that it is shaded like a shadow.
#
# WHAT THIS LANE ASSERTS, AND WHAT IT DOES NOT.
#
# It asserts that nothing asks the renderer to draw a polygon with no material.
# Without the shader below that happens nine hundred times a run; with it, not
# once. That is the whole of the change and it is a real one.
#
# It does NOT assert that the shadow is visible, and it cannot yet. The camera
# here is first person, so the ground under the player's feet is behind it, and
# cg_thirdPerson does not move it - set at startup it changes nothing, the frame
# comes back identical to the pixel. Whatever decides third person in single
# player is not that cvar alone, and finding out is a separate piece of work
# from this one. Until then the colour below is unobserved, and it is left in
# place rather than made grey because the day this lane can photograph the blob
# is the day it wants a colour nothing else uses.
#
# Magenta because nothing else in this fixture is: the floor is white, the props
# are 51,102,204 and 204,51,51, the sky faces are their own six, and a colour
# that collides with one of those is a check that passes for the wrong reason.
if [ "${DF3_SMOKE_SHADOW:-0}" = "1" ]; then
    cat > "$RUN/base/shaders/df3_shadow.shader" <<'SHADEREOF'
// The name is not ours to choose: cg_main.cpp asks for "markShadow" by that
// exact string, and a shadow shader under any other name is a shadow shader
// nothing looks for.
markShadow
{
	polygonOffset
	{
		map $whiteimage
		rgbGen const ( 1 0 1 )
		blendFunc GL_ONE GL_ZERO
	}
}
SHADEREOF

fi

# TWO MAPS NAMED THE WAY A TIER MISSION IS NAMED.
#
# The hub lists maps/t<N>_*.bsp because that is how the GAME decides a map is a
# tier mission - g_target.cpp records a completed level in tiers_complete by
# exactly that test - so the fixture needs two files with those names and
# nothing else. They are never loaded: the check is about what the screen finds
# on the disk and what it does with tiers_complete, and loading a mission would
# end the lane.
#
# Two rather than one, and one of them marked finished, because "lists what is
# installed" and "knows what is done" are two claims and a single row cannot
# carry both.
if [ "${DF3_SMOKE_GAMECMD:-0}" = "1" ]; then
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/t1_smokea.bsp" >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/t1_smokeb.bsp" >/dev/null

    {
        echo "wait 5"
        echo "entitylist"
        echo "wait 10"
        echo "exitview"
        echo "wait 10"

        # THE FORCE SCREEN, SPENDING ITS ONE POINT AND TAKING IT BACK.
        #
        # Here rather than in a lane of its own because the screen needs a
        # RUNNING GAME: everything it shows comes through src/engine/api/loadout.h,
        # which answers nothing when there is no player, and this lane is
        # already standing in a map.
        #
        # The point goes on Heal, which is force power nought and which the
        # fixture player does not have - so the level moves from nought to one
        # and the row's state moves from ordinary to taken. Then the second
        # click, on Jump, has to be REFUSED, because one point is the whole
        # rule this screen is a port of. Then the point comes back and the level
        # is nought again.
        #
        # Four states in one walk, and none of the four is provable without the
        # others: a screen that always allows would pass the first, a screen
        # that never allows would pass the second, and a screen that allows once
        # and cannot undo would pass both.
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
        #
        # The comment that stood here described a mechanism that does not
        # exist, which is the worst shape a hole can have - it looks closed.
        # It said the lane "goes through the game's own console, which forces
        # past" the ROM flag "the same way the game module does". There is no
        # such line in this config and there never was one.
        #
        # What is true: tiers_complete is declared CVAR_ROM in cl_ui.cpp, and
        # the only writer of it in the tree is the game module, recording a
        # level it has just seen finished. A stand standing in a fixture cannot
        # do that, and should not pretend to. So the state this hub is asked
        # about is the honest one - two missions installed, none finished - and
        # BOTH halves of that are claims. Two is the enumeration the second
        # fixture map exists for; zero is what an empty tiers_complete has to
        # produce, and a hub that called a mission finished on an empty list
        # would open the way onward to a player who had never been there.
        echo "set cl_rmlMenu rml/missions.rml"
        echo "wait 30"
        echo "inspector_text tier_name"
        echo "inspector_text map_t1_smokea"
        echo "inspector_style tier_next display"
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN/base/df3_gamecmd.cfg"

    INMAP_STEP+=( +exec df3_gamecmd.cfg +wait 40 )
fi


# The map's own furniture, photographed twice: as early as a frame can be had,
# and again once everything has settled.
#
# Two frames rather than one, because the question is not whether a prop draws.
# It is WHEN. A misc_model_breakable gets its model through G_ModelIndex, which
# is a configstring index, and cgame turns that index into a renderer handle in
# two different places: the loop in CG_RegisterGraphics, which runs behind the
# loading screen, and CG_ConfigStringModified, which runs when a configstring
# arrives afterwards. A prop that goes through the first is there when the level
# appears. A prop that goes through the second arrives late, visibly, in front
# of the player - which is what was reported from hardware about the tree in the
# first mission, and about characters missing from cutscenes.
#
# So the early shot is the measurement and df3_inmap, the settled frame of the
# same map, is its control. The
# prop is cyan and nothing else in this fixture is; if the colour is in the late
# frame and not in the early one, the pop-in is reproduced without a retail map,
# and if it is in both then whatever is happening on hardware is not this.
#
# Thirty frames rather than zero, and the number is measured. Shots every few
# frames after the map command give, in cyan pixels of prop and white pixels of
# floor:
#
#     +6    prop 0      floor 0          the screen wipe, covering everything
#     +16   prop 5749   floor 140031     the wipe clearing
#     +30   prop 5776   floor 271225     and from here to +646, unchanged
#
# That series was taken on an idle machine. Under CI load the same thirty frames
# landed at 5700 rather than 5776 - the wipe was not quite finished - and the
# equality below failed on seventy-six pixels of edge. So the number is sixty,
# not thirty: still a fraction of the two hundred the settled shot waits, and
# far enough past the wipe that how busy the machine is does not decide it.
#
# The floor under this is the wipe itself. Nothing can be measured while the
# screen is covered, so "as early as possible" means "as early as the wipe
# allows", and pinning an equality to an instant that moves with machine load is
# the same mistake the sky frame in the depth pre-pass lane cost a day on.
#
# What the pair says as it stands: on this bench a prop the MAP owns is drawn in
# the same frame the floor is, and the two counts are equal at thirty frames and
# at two hundred. The pop-in reported from hardware is therefore NOT the plain
# configstring path - a model named in a map entity goes through
# CG_RegisterGraphics behind the loading screen and is ready when the level
# appears. Whatever arrives late there arrives by some other route, and the
# candidates left are an entity a script spawns after the level has started,
# whose G_ModelIndex lands after that loop has run, or a model list long enough
# for something in it to be missed. Neither is reachable from a fixture with two
# models in it and no scripts; this lane is what will notice if the route that
# DOES work stops working.
#
# The early shot goes INSIDE the load this file already does rather than after a
# second one of its own. That was the first arrangement and it cost the lane
# more than three minutes of wall clock - a whole extra map load and settle, on
# a software rasteriser - for a frame that was already available. The settled
# shot needs no arrangement at all: df3_inmap IS the settled frame of this map.
if [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    INMAP_STEP=( +wait 20 +map df3_room
                 +wait 60 +screenshot_tga df3_prop_early
                 +wait $SETTLE +screenshot_tga df3_inmap )
fi

# Two shots of the same settled scene, separated in time rather than in space.
#
# tcMod is a function of the clock, so one frame of it says nothing: a scrolled
# texture and an unscrolled one look equally plausible in a single picture. The
# measurement is the DIFFERENCE between moments, and everything else in the
# frame is pinned and static, which is what makes that difference attributable.
#
# THREE shots, at 137 frames and then another 83, and both of those numbers are
# the result of a measurement rather than a preference. A tcMod is periodic and
# a rate whose period divides the sampling interval comes back to exactly where
# it started: at 0.5 per second the scroll moved 55 pixels between one pair of
# shots and 0 between the next, at the same rate, because the engine's clock
# does not advance in step with the frame counter. Two unequal intervals and odd
# rates mean aliasing would have to happen on both at once.
#
# AND ON A FIXED CLOCK, which the paragraph above is one measurement short of
# saying outright. It already knows the engine's clock does not advance in step
# with the frame counter; what it did about that was choose two unequal
# intervals so that aliasing would have to happen on both at once. That is a
# defence against a PERIOD dividing the interval, and no defence at all against
# the interval itself changing - and it changes with the load, because a wait is
# frames and a tcMod is milliseconds.
#
# Measured: this lane passed on a sweep dealing twenty-two lanes onto
# twenty-four cores and failed on the same commit dealing twelve, with the
# stretch square moving by ONE count where the check wants twenty. Nothing about
# the lane changed between those two runs except how much of a core it had.
#
# fixedtime 33 gives every frame the game time an idle run at com_maxfps 30
# already gave it, so 137 frames is the same 4.5 seconds it was calibrated on -
# the rates and the two intervals keep their meaning and stop depending on the
# machine. Same instrument as the turn lane and the script lane.
#
# BEFORE THE SETTLE AND NOT AFTER IT, and the first attempt had it after. That
# fixed the two intervals and left the PHASE free: how much game time passes
# between the map appearing and the first shot still depended on how long the
# machine took to draw those frames, and a periodic function sampled at a fixed
# interval from a free starting phase moves by a different amount every time.
# Measured that way: a spread of 56 in the sandbox and 10 on the fast machine,
# from the same commit. With the clock fixed from the map load the settle is
# 200 frames of 33 ms on both, so the phase at the first shot is the same
# number and the three samples are the same three samples.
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
#
# ON BLACK, and the reason is that the note that used to be here was wrong about
# what the crosshair stands on. It said "the crosshair is white and so is the
# fixture's floor". It is not the floor: the middle of this frame is the part of
# the room nobody drew, and the renderer fills that with its own marker grey -
# 0.75 in every channel, see vk_set_clearcolor - which after a tone curve and an
# sRGB encode lands at 216. A white disc on a 216 background differs from it by
# at most 26 levels, and this check reads a difference of 40. The crosshair was
# drawn, in the right place, at the right size - 3919 pixels changed - and the
# check reported it missing.
#
# r_fastsky 1 clears that same area to black instead, which is what a white
# element should be measured against. It is one cvar either side of the pair and
# it changes nothing else: the fixture's default room has no sky surface, so
# there is no sky to skip.
#
# AND THE DIFFERENCE IS READ IN LIGHT, which is what makes this work in the
# lanes that r_fastsky cannot help - the ones whose own fixture fills the middle
# of the screen with a backdrop, so there is no unlit void to blacken. A white
# disc over a bright backdrop differs from it by 23 levels and by 153 of light.
# See tone.py and the note over --light in tga_diff_where.py.
#
# The ceiling went from 4600 to 5600 with it, and that is the same effect from
# the other side: a disc has an antialiased rim, and a rim pixel that is a
# quarter of the way from the backdrop to white is under 40 LEVELS different
# and well over 40 of LIGHT. So the count now includes the edge it always
# should have. Measured: 4931 where the same frame counted 3900 in levels. The
# floor stays at 2800 - it is there to catch a disc that is not drawn, and
# nothing about that changed.
#
# Two consecutive frames from a standing position is the same construction the
# fog stage uses, and the wait is what makes it stable: the shot is queued and
# the file appears a frame later.
# A WAIT AFTER EACH SHOT as well as before it, and this is a defect in the pair
# rather than a precaution. A screenshot is queued and written a frame later,
# and the commands that follow it run immediately - so the two cvars that turn
# the crosshair on were reaching the frame that df3_nocross was still waiting
# for. The pair has been inverted since it was written: the "no crosshair" shot
# held the big disc and the "crosshair" shot held the small default dot. The
# check survived it, because a disc in one frame and not the other is what it
# counts either way, and that is precisely why nobody noticed.
#
# ALL THREE OF THE BLOCKS BELOW GO INTO ONE CFG, and the reason is the ceiling.
#
# These are steps EVERY lane carries - the crosshair pair, the wind zone and the
# debug view - and written as +commands they are twenty-five of the ninety-six
# the engine keeps. Three lanes were over the line because of them:
# smokejormlsettings at 99, smokejolimbs at 98, smokermlsettings at exactly 96,
# and at 96 the engine is already dropping (the count here is a lower bound - it
# splits on any + not inside quotes). All three ended the same way, drawing
# frames with a quiet console until the timeout killed them, and all three were
# read as hangs.
#
# One +exec instead of twenty-five, so the saving lands in every lane at once
# rather than in the three that happened to be over. 99 becomes 75.
#
# The order is the order they were appended in, which is the order the checks
# downstream expect; a cfg is executed a line at a time, so it is the same
# sequence through a different door.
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

# The weather, asked about a place rather than about the world. A wind zone is
# created with a velocity of 800 along +Y over a box around the origin, and then
# the wind is read at a point inside it and at a point far outside. Single-player
# wind is per-zone and the transplanted renderer answered globally for every
# point; this is the difference, printed.
#
# The waits here are short on purpose. Elsewhere in this script a wait is there
# because a screenshot is queued and the file appears a frame later; these
# commands only print, and the print has happened by the next frame. Written at
# twenty frames apiece they cost fifty frames of software rasterising under the
# validation layer, which is what pushed this stage into its timeout.
#
# DF3_SMOKE_WEATHER=0 leaves them out. Not a way to skip a failing check - it is
# how the run answers "is this the weather", which is a question that came up
# the first time the stage hung after a wind zone had been created.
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
} > "$RUN/base/df3_common.cfg"

INMAP_STEP+=( +exec df3_common.cfg )

# AN ITEM NAME LONGER THAN THE BOUND THAT USED TO CLAMP IT, AND ITS CONTROL.
#
# The four .dat loaders carried twelve bounds that computed a length, clamped
# it, printed "too long" and were then read by nobody: the value went to
# G_NewString or into a table search, both of which take the whole string. The
# warning reported a truncation that had never happened, and removing it is a
# change with no picture and no number - unless something stands in that path.
#
# So the fixture's goodie key has a 34-character classname (see LONG_CLASSNAME
# in make_item_tables.py) and this asks the game to find an item by it. "give"
# resolves through FindItem, which is a Q_stricmp against the classname the
# loader stored, so the answer depends on the whole string having survived.
#
# TWO PROBES, because one of them alone proves nothing:
#
#   the full name        has to resolve - if the loader truncated at the old
#                        bound it would not, and this is the only thing here
#                        that says the string arrived whole
#   "item_goodie_key"    the name this item used to have, which is now nobody's
#                        classname, has to answer "unknown item". That is the
#                        proof this lane can SEE a miss: without it a run where
#                        "give" never reached the server at all would pass the
#                        first probe by saying nothing whatsoever.
#
# The count downstream is therefore exactly one, and both directions are wrong:
# two means the full name did not resolve, none means neither probe ran.
#
# THE CONTROL PROBE IS THE OLD NAME AND NOT A PREFIX OF THE NEW ONE, and that
# is the whole of what this check is worth. It was written first as "the first
# 31 characters", which is what a Q_strncpyz under a 32-byte bound leaves - and
# then the mutation that truncates the classname to 31 bytes came back GREEN.
# Measured, not reasoned: with the truncation in, probe one stops resolving and
# probe two STARTS resolving, because 31 characters is exactly what the loader
# now stores. The two swap roles, the count stays at one, and a check whose
# answer is the same on both sides of the defect it names is not a check.
# A control has to be a fixture on which the answer is DIFFERENT.
#
# AFTER df3_common.cfg, deliberately. The goodie key is picked up on the spot -
# Touch_Item runs inside "give" - and every screenshot this lane is judged on
# has already been taken by the time these two lines execute.
if [ "${DF3_SMOKE_GAMECMD:-0}" = "1" ]; then
    ITEM_LONG=$( python3 "$HERE/make_item_tables.py" --print-long-classname )
    {
        echo "wait 10"
        echo "give $ITEM_LONG"
        echo "wait 10"
        echo "give item_goodie_key"
        echo "wait 10"
    } > "$RUN/base/df3_itemname.cfg"

    INMAP_STEP+=( +exec df3_itemname.cfg +wait 40 )
fi

# All twenty-two of them, in their own lane.
#
# The line above photographs ONE view, and twenty-one shader branches went
# uncovered behind it. They are branches: r_debugView selects a term inside the
# lighting shader, so each one is code that either runs or has never run.
#
# THROUGH A CFG, not through the command line, and this cost a run to relearn.
# Twenty-two views is eighty-eight tokens; the engine's command line buffer is
# finite, and when it filled the queue shifted by one token - screenshot_tga
# lost its name and wrote shot2026-08-21_18-20-28.tga, and the name became
# "Unknown command". The failure is a whole lane's worth of steps quietly not
# happening, which is the same shape as the +set trap already written down here.
#
# The names are written out here rather than derived, which duplicates the table
# in tr_init.cpp - so the run also asks the engine how many views it has, and
# the check below holds that number against this list. A twenty-third view added
# there would otherwise go uncovered with nothing saying so.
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
        #
        # Sixteen of the twenty-two views are terms of a LIGHT - its direction,
        # its colour, its attenuation, every dot product with it - so with
        # nothing lighting the squares there is nothing for them to differ
        # about. This does not make the frames tell the modes apart (see the
        # note beside the checks below, and DBG-01); it is here because a lane
        # whose scene is whatever the rest of the run left behind is a lane
        # measuring the schedule, and determinism is worth having on its own.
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
    } > "$RUN/base/df3_debugviews.cfg"

    # Appended LAST, after every other in-map step. Put in the middle it pushed
    # three hundred and sixty frames between the seam model's two photographs
    # and the second one came back with nothing of the colour it looks for -
    # this lane borrows the physical-map fixture, and borrowing means not
    # disturbing what the borrowed checks measure.
    DEBUGVIEWS_CFG=1
fi


# Vertex animation, which is the one kind of animation this bench has never
# drawn - every model in the fixture had a single frame until make_test_md3.py.
#
# testmodel puts a model a hundred units in front of the camera; given a second
# argument it sets frame 1, oldframe 0 and that backlerp, so 1 is the first
# frame and 0 is the second. The square is in a different place in each, so the
# two shots have to differ. A build whose vertex buffer holds one frame draws
# the same picture twice, and that is exactly what this engine did.
#
# Not in the plain lane, and not in the fog lane, for two different reasons.
#
# Plain is the A/B mode: two runs of the same scene compared frame by frame, and
# the depth pre-pass stage is built on it. An animated model does not belong in
# a comparison of two runs - but it did get in, and what it found is worth
# keeping: with r_depthPrepass 1 the second shot differs by 184 pixels, worst
# channel delta 255. That is the pre-pass changing the picture for a mesh drawn
# through the batch path, which is a defect the pre-pass stage exists to catch
# and which nothing could reach while every mesh went through the vertex
# buffer. Written down; r_depthPrepass is off by default.
#
# Fog used to be the other one, and the reason was written down here as an open
# defect: "with these four steps added, a fog run stops responding at the end -
# stuck inside the driver in vk_present_frame, on the frame after the last
# screenshot, three times out of three". It said something about the batch mesh
# path leaving state the fog pass chokes on.
#
# THERE IS NO HANG. Line 20 of that run's log says what happened:
#
#   WARNING: the command line holds more than 96 +commands; the last 9 were
#   dropped and will not run
#
# The last nine were +r_drawfog 1, the fog screenshot, imagelist and +quit. The
# engine drew the frame before them, ran out of things to do, and rendered an
# idle map until the harness killed it - and an idle render loop's main thread
# is always inside vk_present_frame, which is what the stack said and what was
# read as a deadlock. Confirmed by measurement rather than by reasoning: the
# futex the main thread waits on CHANGES between samples, so it is cycling
# rather than stuck, and the engine answers SIGTERM and shuts down cleanly.
#
# The bench already had a check for exactly this - forbid 'were dropped and will
# not run', a few hundred lines down - and it never fired, because the steps
# were taken OUT of the fog lane on account of the hang they were thought to
# cause. The check could not see the configuration that would have tripped it.
#
# Eleven +commands become two. That is the same fix the seam steps already use,
# and it is why they use it.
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
    } > "$RUN/base/df3_md3.cfg"

INMAP_STEP+=( +exec df3_md3.cfg +wait 110 )

# The lit one, which is the only picture on this bench where a normal decides a
# colour. One frame, so it can be compared with itself; two quads sharing a
# middle edge whose vertices are duplicated with normals forty degrees apart, so
# there is a seam to close.
#
# Through a config file, because the command line has a limit and this went over
# it: the engine said "were dropped and will not run", one line among several
# hundred, and every screenshot after that point was taken with half the setup
# missing. The bench's own check caught it, which is the second time - the same
# thing happened when the character shots were added. Anything adding more than a
# couple of steps belongs in a cfg from the start.
{
    # THE EXPOSURE IS PINNED, because this check is about a seam and not about
    # how bright the room is - the same reason the turn lane pins fixedtime.
    #
    # These two models are testmodels with rgbGen lightingDiffuse, so what they
    # show IS the entity's light, and r_entityMinLight is part of that light.
    # Its default moved from 32 to 0 with PBR-47, which changes the exposure of
    # every frame here without changing one thing about the normals: the same
    # step across the seam is worth a different number of LEVELS depending on
    # where on the tone curve the two sides happen to sit, and the curve is
    # steep at the bottom.
    #
    # A number that moves when the exposure moves is a number about the
    # exposure. Pinned at what it was measured under, so it keeps meaning the
    # seam, and put back to the default straight afterwards.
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
} > "$RUN/base/df3_seam.cfg"
INMAP_STEP+=( +exec df3_seam.cfg +wait 120 )
fi

# The character, framed so that a person can see what he is wearing.
#
# Every other shot in this file is of the room. The player is in most of them -
# single player forces the third-person camera - but he is small, off centre and
# the same colour as the floor, so no assertion here has ever been about him and
# the two false reproductions of the custom-skin defect both came from reading
# floor pixels as model pixels.
#
# So: pin the camera, push it back far enough that the whole model fits, drop the
# pitch so the camera looks at him rather than over him, and take one shot from
# behind and one from the front. Nothing is asserted about the result - this is a
# lane for looking, and it is the only honest kind of lane for a question whose
# answer is "does his face have the right texture on it".
#
# This lane is for LOOKING, and it cannot be used for comparing. Measured, after
# a claim was made on it that turned out to be false: two runs of the identical
# binary with the identical settings differ by
#
#     df3_char_front   26321 pixels
#     df3_char_face    5842 pixels
#     df3_char_back    4025 pixels
#
# because the character is ANIMATED. His idle plays against real time, so two
# runs are at different points in it, and no amount of pinning the camera changes
# that - setviewpos resets the camera damping exactly and the man is still
# breathing. A difference of forty thousand pixels was read here as the effect of
# a change and it was the floor.
#
# So: to prove something about a model's shading from a picture, the model has to
# hold still. What is missing is a fixture model that is static, LIT - the
# fixture's own models are rgbGen const, which ignores normals entirely, so no
# change to a normal can ever show on one - and carrying a duplicated vertex.
# Written down rather than worked around, because a lane that cannot see a thing
# must not be used to say the thing happened.
#
# It goes into a config file rather than onto the command line, and that is not
# tidiness. The command line here is already long enough that adding ten more
# "+" arguments overflows the command buffer, and what the engine says when it
# does is "were dropped and will not run" - one line among several hundred, with
# every screenshot still written and every check still passing on frames that
# were taken with half the setup missing. A cfg is executed a line at a time and
# has no such limit.

# A player model with no textures of its own, and a skin name that will not
# register. This is the retail shape, and until it was measured this bench had
# the opposite of it.
#
# Every surface in the retail kyle/model.glm carries an EMPTY shader name - all
# eighty-two of them, read out of the file with a struct reader. The comment in
# the gamecode said the other thing ("it still loads the default skin's tga's
# because they're referenced in the .glm") and had said it since 2003. So a skin
# that fails to register is not a model falling back to its own materials, it is
# a model with no materials, drawn through the default shader: the black and
# white man in the frames that found this.
#
# The fixture's committed model.glm bakes df3/smoke into its one surface, which
# means it can never show that failure. Rather than change the committed model -
# every other lane's expected colours come from it - this puts a second player
# model beside it with the shader names taken out, which is the retail shape, and
# gives it one skin file.
#
# It is a copy of the committed model rather than a fresh one from
# make_test_glm.py's defaults, and that was learned the hard way: a model built
# with the defaults has no tags and the wrong bone count, G_SetG2PlayerModelInfo
# rejects it, the gamecode quietly falls back to a mouse md3 and the frame
# contains no character at all. Which duly failed the check below, for a reason
# that had nothing to do with skins.
#
# Then the lane asks for a three-part skin the model does not have. Anything
# other than model_default takes the "|head|torso|legs" branch in the Academy
# gamecode, and a model with no such parts registers nothing. What should happen
# is the fallback to model_default.skin - green here. What used to happen is no
# skin at all.
#
# No retail data, so this one can live in CI.
if [ "${DF3_SMOKE_SKINFALL:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/players/df3bare"
    python3 "$HERE/glm_strip_shaders.py" \
        "$RUN/base/models/players/df3/model.glm" \
        "$RUN/base/models/players/df3bare/model.glm" >/dev/null
    printf '// The only place this model has any textures at all.\nbody,df3/skin_body\n' \
        > "$RUN/base/models/players/df3bare/model_default.skin"
    DF3_SMOKE_CHAR=df3bare
    DF3_SMOKE_CHAR_SKIN=a1
    DF3_SMOKE_CHARSHOT=1
fi

# A character wearing a material with a normal map on it.
#
# The bench ran the physically-based renderer for weeks and never drew a single
# physically-based draw. A shader permutation is generated from what a material
# asks for, and no material here asked for a normal map, so the permutation that
# reads descriptor set five was never generated and the code that binds set five
# was never run. It was wrong - the DrawItem path bound sets zero to four and
# pushed nothing into five - and the first draw that exercised it was a
# segmentation fault in a lavapipe worker thread, found with a retail model.
#
# This lane produces such a draw with no retail data: two flat maps from
# make_test_material.py and the df3/pbr_body material that names them, on the
# fixture's own character.
if [ "${DF3_SMOKE_PBRCHAR:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/players/df3pbr" "$RUN/base/textures/df3"
    python3 "$HERE/make_test_material.py" "$RUN/base/textures/df3" >/dev/null

    # The committed model with its shader names taken out, so the only material
    # it can get is the one the skin file names. Same tool the skin lane uses.
    python3 "$HERE/glm_strip_shaders.py" \
        "$RUN/base/models/players/df3/model.glm" \
        "$RUN/base/models/players/df3pbr/model.glm" >/dev/null
    printf '// The material with the normal map, and nothing else.\nbody,df3/pbr_body\n' \
        > "$RUN/base/models/players/df3pbr/model_default.skin"

    DF3_SMOKE_CHAR=df3pbr
    DF3_SMOKE_CHARSHOT=1
    DF3_SMOKE_PBR=1
fi

# A NORMAL MAP THE RENDERER MAKES ITSELF, out of the albedo.
#
# r_genNormalMaps is a compute shader that approximates a normal map from a
# baked diffuse texture for any stage that has none. It is latched, it is off
# by default, and no material in this fixture had ever been in a position to
# use it - which puts it in the same category as the weather code, the menu
# model, the goggles and the two-dimensional scissor, every one of which turned
# out to be broken the first time it ran here.
#
# It also happens to be the cheapest answer to a question worth answering: how
# much does surface relief buy on retail art, with no new assets at all.
#
# The character wears df3/genn - an albedo and nothing else - and the albedo is
# a hard-edged checkerboard, because what the generator reads is the brightness
# SLOPE and a flat colour would produce a flat normal and an unchanged frame.
# A NORMAL MAP THE RENDERER HAS TO GO LOOKING FOR.
#
# FindStagePhysicalMaps strips the extension off a stage's own image name,
# appends _n, _rmo and six other suffixes in turn, and takes the first that
# loads. That is the only way to give a surface a normal map without owning its
# shader - which is the whole of what putting detail on a retail map means, and
# the reason this exists at all - and it had never run on this bench, because
# every material here names its normal map outright and the search is skipped
# when one is already set.
#
# DF3_SMOKE_SUFFIX_NONE leaves the _n file out. That is the mutation, and it is
# the only one that separates "the search found it" from "the search ran".
if [ "${DF3_SMOKE_SUFFIXMAP:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/players/df3sfx" "$RUN/base/textures/df3"

    SUFFIX_ARGS=( --suffix )
    if [ "${DF3_SMOKE_SUFFIX_NONE:-0}" = "1" ]; then
        SUFFIX_ARGS+=( --no-normal )
    fi
    python3 "$HERE/make_test_material.py" "${SUFFIX_ARGS[@]}" \
        "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/glm_strip_shaders.py" \
        "$RUN/base/models/players/df3/model.glm" \
        "$RUN/base/models/players/df3sfx/model.glm" >/dev/null
    printf '// An albedo and no normal map named, so the search runs.\nbody,df3/suffix\n' \
        > "$RUN/base/models/players/df3sfx/model_default.skin"

    DF3_SMOKE_CHAR=df3sfx
    DF3_SMOKE_PBR=1
    export DF3_SMOKE_CHAR DF3_SMOKE_PBR
fi


# A Ghoul2 model standing in a menu, which is a subsystem this bench has never
# drawn through.
#
# The menu SYSTEM does run here - the fixture's mainMenu is what the first
# screenshot of every run is a picture of - but every item in it until now was a
# coloured rectangle. Item_Model_Paint, its own refdef, its own light and the
# whole of the asset_model and model_g2skin path had never executed, and that is
# where the untextured lightsaber hilt lived.
#
# The model is generated with df3/glm_baked, which is pure blue and which
# nothing else in this fixture draws, so "the model kept its own materials" is a
# colour rather than an impression.
if [ "${DF3_SMOKE_MENUMODEL:-0}" = "1" ] || [ "${DF3_SMOKE_MENULIGHT:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/players/df3menu"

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
    python3 "$HERE/make_test_glm.py" \
        "$RUN/base/models/players/df3menu/model.glm" \
        --upright \
        --shader "$MENU_SHADER" \
        --model-name models/players/df3menu/model.glm >/dev/null

    # AND A DOCUMENT TO STAND IT IN, because the menu it used to stand in is
    # gone.
    #
    # This lane was written against ui/df3_model.menu and Item_Model_Paint - the
    # old menu system drawing a Ghoul2 model, with its own refdef and its own
    # light. That system has been deleted, so the path the lane covered no
    # longer exists; what draws a model in a screen now is Df3ModelElement, and
    # it has the same two questions to answer. The model keeps its own
    # materials, and the light the client puts in front of it is the right
    # strength.
    #
    # The document is written HERE rather than shipped because the model it
    # names is generated here. It is deliberately bare - no rows, no title -
    # so that the only thing in the frame worth counting is the model.
    mkdir -p "$RUN/base/rml"
    cat > "$RUN/base/rml/df3_menumodel.rml" <<'EOD'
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
    } > "$RUN/base/df3_menumodel.cfg"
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
        # And a close-up of the head and shoulder, which is where the other two
        # questions about this model live: the faceting at texture seams that
        # has been there since 2003, and whether the face animates or cuts.
        # The vertical offset raises the CAMERA and leaves the aim where it was,
        # so a bigger number does not frame something higher - it looks down
        # from further up, and the man slides towards the bottom of the picture.
        # Measured: at range 24 an offset of -30 fills the frame with his belt
        # and +12 puts the top of his head at three quarters of the way down.
        # The aim is what has to move, and that is the pitch offset - positive
        # is downwards, the same sign convention as every other pitch here.
        #
        # Three of them in one pass, because a run of this lane is a quarter of
        # an hour and guessing twice costs half an hour.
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
    } > "$RUN/base/df3_char.cfg"
    INMAP_STEP+=( +exec df3_char.cfg +wait 200 )
fi

# TURNING ON THE SPOT, which is the thing a character in this game does that
# looks worst.
#
# The player pivots around his own axis like a turret instead of stepping. The
# cause is one line - cg_players.cpp sets cent->pe.legs.yawAngle to the body's
# yaw every frame, so the legs never lag and there is never a difference for a
# turn animation to resolve - and the animations for it exist in the retail
# skeleton, behind cg_turnAnims, off by default, under two FIXMEs from the
# authors saying exactly this.
#
# Before any of that is touched the bench has to be able to see a turn.
# +right is the engine's own turn key and cl_yawspeed the rate, so this turns
# the player through a known angle with no mouse anywhere.
#
# HERE, next to the character lane, and not at the end of the file with the
# other late steps: this runs while the FIRST room is loaded. The first attempt
# was appended at the end, by which time the run has moved to the second room,
# and setviewpos put the player somewhere its camera could not see him - a
# frame with no man in it, which reads exactly like a model that failed to
# draw.
if [ "${DF3_SMOKE_TURN:-0}" = "1" ]; then
    # A CHARACTER THE FIXTURE ACTUALLY DRAWS, built the way the lanes that
    # succeed at it build one.
    #
    # This cost most of a session on its own. The fixture's default player -
    # g_char_model df3, skin model_default - does not appear in the frame at
    # all, and every lane in this file that photographs a character quietly
    # works around that by making its own: a copy of the committed model with
    # its shader names stripped and a one-line skin file beside it. That is
    # what the skin-fallback, physical-material and generated-normal lanes each
    # do, and it is why they see a man while a lane written from first
    # principles sees an empty room.
    #
    # The note in the shadow lane blamed the camera for the same symptom -
    # "the camera here is first person" - and that was wrong: measured, moving
    # cg_thirdPersonRange from 55 to 200 moves the view by twenty-two thousand
    # pixels, so the camera is behind him exactly as asked. There is simply
    # nobody there.
    # AND A CHARACTER THAT IS NEVER EDGE-ON, which the shared model is.
    #
    # The fixture's model is one quad, so there is an angle at which it draws
    # nothing at all - and a lane that turns the camera all the way round walks
    # through that angle every time. This one pays for it twice over: it takes
    # the same turn in two modes and compares them, and the two modes reach the
    # edge-on angle at DIFFERENT moments, because the body's yaw lagging the
    # view's is the whole of what it measures. Measured, one pair of ten had the
    # model in both, and the check that wants two said so.
    #
    # --cross writes two quads at right angles, each wound both ways, so no yaw
    # leaves it invisible and no direction is a back face. Written here rather
    # than by stripping the shared model, because the shared model is
    # photographed by half a dozen other lanes and its shape is in their
    # numbers.
    mkdir -p "$RUN/base/models/players/df3turn"
    python3 "$HERE/make_test_glm.py" \
        "$RUN/base/models/players/df3turn/model.glm" \
        --cross --shader df3/skin_body >/dev/null
    printf '// The only place this model has any textures at all.\nbody,df3/skin_body\n' \
        > "$RUN/base/models/players/df3turn/model_default.skin"
    DF3_SMOKE_CHAR=df3turn

    {
        # A blank sky, and only for these frames. The camera follows the
        # player's yaw, so when he turns the ROOM sweeps past while the man
        # stays where he is on the screen: measured, the frame changed by
        # 564572 pixels and 26519 of them were him. r_fastsky leaves the sky as
        # the clear colour and cuts that to him and the floor's edge.
        #
        # Set here rather than for the run, because three checks in this file
        # are about the sky and one is about the screen wipe, and a run with no
        # sky fails all four while talking about something else.
        echo "set r_fastsky 1"
        echo "cg_thirdPerson 1"
        echo "cg_thirdPersonRange 55"
        echo "cg_thirdPersonVertOffset -12"
        echo "cg_thirdPersonPitchOffset 0"
        echo "setviewpos 0 0 -15 90"
        echo "wait 60"
        echo "cl_yawspeed 90"

        # FIXEDTIME, BECAUSE A TURN IS DEGREES PER SECOND AND A SHOT IS FRAMES.
        #
        # cl_yawspeed is degrees of yaw per second of REAL time: CL_AdjustAngles
        # multiplies it by cls.frametime, which is however long the last frame
        # actually took. The shots below are taken every twenty FRAMES. On an
        # idle machine at com_maxfps 30 that is 33 ms a frame, three degrees a
        # frame, sixty degrees a shot. On a machine running twenty-two lanes at
        # once a frame can take two hundred milliseconds, and then twenty frames
        # is a full circle - the character comes back to where he started and
        # the check reports that the feet did not move.
        #
        # That is exactly what the sweep of 29.08 reported: five of five frames
        # changed and 0.070 of displacement here, three of five and 0.015 on his
        # machine, on the same commit. The lane was measuring the load average.
        #
        # fixedtime hands every frame the same number of milliseconds whatever
        # the machine is doing - see the note beside the light-volume lane,
        # which learned this first. Thirty-three keeps the geometry the idle run
        # already had, so this changes what the check is exposed to and not what
        # it sees.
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
            echo "+right"
            for shot in 1 2 3 4 5; do
                echo "wait 20"
                echo "screenshot_tga df3_turn_${mode}_$shot"
            done
            echo "-right"
            echo "wait 30"
        done

        echo "fixedtime 0"
        echo "cg_turnAnims 0"
        echo "cg_thirdPersonVertOffset 16"
        echo "cg_thirdPersonRange 50"
        echo "set r_fastsky 0"
        echo "wait 20"
    } > "$RUN/base/df3_turn.cfg"

    INMAP_STEP+=( +exec df3_turn.cfg +wait 400 )
fi

# THE LIGHT EVERY MODEL GETS WHATEVER THE MAP SAYS - PBR-47.
#
# R_SetupEntityLighting adds a fixed 32 of 255 to the ambient of every entity,
# under a condition whose flag was commented out of its own test. It is id Tech
# 3's, it is an eighth of full light, and no cvar could see it: r_ambientScale
# multiplies what came out of the light grid and this lands afterwards, and the
# tone curve only ever sees the sum. It is r_entityMinLight now, and it defaults
# to 0 - the code doing what its own comment says.
#
# WHAT MAKES THIS MEASURABLE IS TAKING THE MAP'S LIGHT AWAY. In a lit room the
# add is a small part of a large number and the clamp on ambient hides the rest;
# with r_ambientScale and r_directedScale at zero and no dynamic lights, it is
# the ONLY light on the model, so the settings are the difference between a lit
# surface and a silhouette. That is also the honest picture of what the cvar
# decides on a retail map: the grid's ambient is low nearly everywhere - 1.57%
# of samples on the ceiling across all 106 retail BSPs - so this add is a large
# share of what lights a man standing in an unlit corridor.
#
# A TESTMODEL AND NOT THE PLAYER, and the first version got that wrong in a way
# worth recording. It made a lit character out of the fixture's player model,
# which meant every OTHER shot in the run had a lit man in it too - and the seam
# check, which scans for a shape and measures the biggest step of shading inside
# it, found him instead of the seam: 28870 pairs and a step of 42 at the bottom
# of the frame, where his edge meets the floor, against 17280 pairs and a step
# of 1 on the model it was written for. The lane was red and the reason had
# nothing to do with what it measures.
#
# make_test_seam.py already builds exactly the right instrument - one surface,
# rgbGen lightingDiffuse, so what you see IS the entity's light - and testmodel
# puts it in front of the camera and takes it away again, touching nothing else
# in the run.
if [ "${DF3_SMOKE_MINLIGHT:-0}" = "1" ]; then
    mkdir -p "$RUN/base/models/df3"
    python3 "$HERE/make_test_seam.py" "$RUN/base/models/df3/minlight.md3" \
        --no-seam --frames 1 >/dev/null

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
    } > "$RUN/base/df3_minlight.cfg"

    INMAP_STEP+=( +exec df3_minlight.cfg +wait 220 )
fi

# The walk for the grid's two halves; the room and the model are built at the
# top of this file, beside the sun's.
#
# YAW 90, WHICH IS +Y, AND THAT IS THE WHOLE REASON THE MODEL LANDS WHERE IT IS
# WANTED. CG_TestModel_f puts the entity a hundred units along the view axis, so
# the heading decides which grid cell it stands in: facing +Y it keeps the
# camera's x, and x is the axis the fixture's grid is split along. Facing the
# default heading it would walk out of the half it was put in.
#
# The room is 512 across and the grid is nine cells; the split is at cell four,
# so -160 is inside the low half by two cells and +160 is inside the high half
# by two. Neither is near the boundary, which matters because
# R_SetupEntityLightingGrid interpolates over the eight cells around a point: a
# model standing ON the seam would read the average of both records and the two
# frames would agree for a reason that has nothing to do with the shift.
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
    } > "$RUN/base/df3_gridhot.cfg"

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
    #
    # WHY THIS IS THE ONE THING MISSING BEFORE THE TWO INTERPRETER TREES ARE
    # MERGED. Of the 1162 lines that still differ between src/game/ja/icarus and
    # src/game/jo/icarus after the mechanical vocabulary is normalised, 543 are
    # Load, Save and SaveCommand in the three classes. This lane is the only
    # place in the bench that saves and loads at all, and it does it on
    # df3_room - a map with no script on it. So those 543 lines are the largest
    # difference between the two trees and the only part of them that nothing
    # here has ever executed with anything in it.
    #
    # The shape is a print, a long wait, and a second print. The save is taken
    # while the wait is pending, so the sequencer has a queued task, a timer and
    # a block to write; the load has to bring all three back or the second print
    # never comes.
    #
    # AND THE COUNT IS THE POINT, NOT THE PRESENCE. A load that re-spawns the
    # map and starts the script again ALSO ends with the second line in the log
    # - later, and after saying the first line twice. Presence cannot tell that
    # from a restored sequencer; two counts can. Nothing is asserted this round
    # for exactly that reason: which of the two happens is not known, and
    # guessing it into a check is how the last three fixtures went wrong.
    python3 "$HERE/make_test_ibi.py" "$RUN/base/scripts/df3_saved.ibi" \
        --print "!DF3 SAVE BEFORE" --wait 10000 --print "!DF3 SAVE AFTER" >/dev/null
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_saved.bsp" \
        --script df3_saved >/dev/null

    # And then stop. The second map below is there to move the media level
    # counter, which the run without the round trip already checks; doing both
    # in one run pushes a software rasteriser past the timeout for no more
    # coverage.
    #
    # "give health" first, and it is not decoration. SV_SaveGame_f refuses to
    # save a dead player, and it decides that by reading the health out of the
    # client's snapshot ring at the current outgoing sequence - a slot that has
    # not necessarily been written yet on a fixture map with nothing in it. The
    # refusal prints through SE_GetString, which on a fixture with no string
    # table prints an empty red line, so the run looked like the save had simply
    # not happened.
    INMAP_STEP+=( +give health +wait 20
                  +save df3_save +wait 60
                  +load df3_save +wait $SETTLE +screenshot_tga df3_loaded
                  +exec df3_thumb.cfg +wait 40 )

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
    #
    # This bench has started the renderer several hundred times and shut it down
    # once per run, at the end, on its way out. It had never once done the thing
    # a player does from the video menu: destroy every Vulkan object while the
    # game is running and make them all again. On the hardware that crashes, and
    # so does quitting from the menu, and both crash reports name the same line
    # - vkDestroyDevice inside vk_shutdown - so whatever it is, it is a thing
    # this lane can reach and nothing here was reaching it.
    #
    # The wait afterwards is long because a restart reloads every shader, image
    # and model, and under a software rasteriser with the validation layer on
    # that is not quick. The screenshot is the evidence that the engine is still
    # drawing on the other side of it rather than merely still running.
    if [ "${DF3_SMOKE_VIDRESTART:-0}" = "1" ]; then
        # Markers, because "it crashes somewhere in the next two hundred and
        # forty frames" is not a place.
        #
        # The restart is followed by a run of short waits with an echo between
        # each, so the last line in the log says how far the engine got. The
        # frames are what matters: a fault during re-initialisation dies before
        # the first marker, and one that needs drawing dies after some number of
        # them. Through a config file - the command line has a limit and this
        # bench has overflowed it twice.
        {
            echo "vid_restart"
            for n in 1 2 3 5 10 20 40 80 160; do
                echo "wait $n"
                echo "echo DF3MARK frames $n"
            done
            echo "screenshot_tga df3_vidrestart"
            echo "wait 20"

            # AND THE OTHER KIND OF RESTART, which is the expensive one.
            #
            # A vid_restart keeps the device now: what it is asked for is a
            # pipeline, an attachment, an image or a material, and none of those
            # is a reason to destroy the machine they are built on. Four
            # settings ARE the device - which card, the colour format, the
            # upload queue, the presentation depth - and those take it apart.
            #
            # r_uploadQueue is the one to move here because both of its values
            # are known to work: smokenoqueue runs a whole lane with it off. So
            # the lane ends in a configuration another lane already photographs,
            # and what is new is the road it took to get there.
            echo "r_uploadQueue 0"
            echo "vid_restart"
            for n in 1 2 5 10 20 40 80 160; do
                echo "wait $n"
                echo "echo DF3MARK device frames $n"
            done
            echo "screenshot_tga df3_vidrestart_device"
            echo "wait 20"
        } > "$RUN/base/df3_vidrestart.cfg"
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
    fi

    # The fog and the picmip lanes live here, on the second map, and a lean run
    # keeps them: they sat inside the guard the headings above had, and the
    # first lean sweep (24.09) lost all six of their measurements to it -
    # lane_queue.py covers named both.
    if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ]; then
    if [ "${DF3_SMOKE_FOG:-0}" = "1" ]; then
        # The fog, measured against itself.
        #
        # Two frames from one standing position, seconds apart, differing by one
        # cvar. That shape is the point: comparing a fog frame from one run against a
        # no-fog frame from another run is comparing two camera positions as well,
        # and this bench has already spent an afternoon on exactly that mistake
        # (DF3_SMOKE_PLAIN, and the note above it). Within a single run, with the
        # player settled and the view pinned, the only thing that changes between
        # these two screenshots is r_drawfog.
        #
        # The view is pinned here the same way a plain run pins it: no trailing
        # third-person camera, no view bob. Those move on real time, and real time is
        # what the frame counter is not.
        #
        # r_drawfog is 0 for the whole run otherwise, because a global fog repaints
        # the clear colour and washes every other colour check in this file.
        #
        # Through a file, and this lane is where the reason is clearest. Thirteen
        # +commands become two, and the thirteen were what pushed the fog run past
        # MAX_CONSOLE_LINES the moment the animated model was added back to it -
        # first taking nine commands with them and then, after the model steps
        # moved to a file of their own, taking exactly one: the +quit. A run whose
        # +quit was dropped does not end, and a run that does not end is read as a
        # hang. That happened twice on this bench for two different reasons and
        # cost days both times.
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
        } > "$RUN/base/df3_fog.cfg"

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
#
# A skybox is six images plus a set of conventions about which way up each of
# them goes, and those conventions are not written down anywhere - they are
# implied by a table of axis swaps in tr_sky.cpp. A flat blue sky cannot tell
# anyone whether a change to how the sky is sampled kept them. So the fixture's
# faces each carry their own colour, a marker in one corner and a stripe down one
# edge, so which face is up and which way round it is are both answerable from
# the picture.
#
# Looking along +Y shows "bk", not "lf": DrawSkyBox indexes the images through
# sky_texorder = { 0, 2, 1, 3, 4, 5 }, which swaps the second and third. That is
# measured, not assumed - the first guess was "lf" and the screenshot said green.
python3 "$HERE/make_test_sky.py" "$RUN/base/textures/df3" sky >/dev/null

# A model with two frames in it, and the only one in this fixture that has more
# than one. That is not a detail: the vertex buffer built for an MD3 holds a
# single frame, so every animated model was drawn frozen at its first - and
# nothing here had a second frame to be frozen at. See make_test_md3.py.
mkdir -p "$RUN/base/models/df3"
python3 "$HERE/make_test_md3.py" "$RUN/base/models/df3/anim.md3" >/dev/null

# And a model whose shading can be measured: still, lit, and seamed.
#
# Everything else in this fixture is rgbGen const, which means no change to a
# normal, a light or a shading term could alter one pixel of any model here. A
# weld of model normals was landed and reported with a number that turned out to
# be the noise floor of an animated character, precisely because there was no
# still, lit model to look at instead. See make_test_seam.py.
python3 "$HERE/make_test_seam.py" "$RUN/base/models/df3/seam.md3" >/dev/null

# The same model with ONE frame, which is what sends it through the vertex buffer
# instead of the batch - two different draw paths, and until this fixture existed
# only one of them had ever been looked at. Every prop, every weapon on the
# ground and every piece of debris in the game is a single-frame MD3.
python3 "$HERE/make_test_seam.py" "$RUN/base/models/df3/seam1.md3" --frames 1 >/dev/null

# The screen wipe used to need a mask picture here, and without it the engine
# printed "no screen wipe" and skipped the whole dissolve path - which is how a
# crash lived there undisturbed: R_DissolveCaptureScreen compared image_t::width,
# the size that was asked for, against the capture size, when what it had built
# was uploadWidth - the size after clamping to glConfig.maxTextureSize, which is
# 2048. Wider than that, the two disagree and it uploads sixteen times more
# texels than the image holds. The wide lane runs at 2560, so it is the one that
# reaches it; below 2048 nothing is clamped and nothing goes wrong.
#
# The boundary is geometry now, so there is no file to generate and no
# configuration in which the path is skipped. That is the better state: the
# capture above is exercised by every run rather than by every run that
# remembered to write a fixture.
# The sky room's floor carries a texture wider than the renderer used to keep.
# See the shader, and the require below.
python3 "$HERE/make_test_sky.py" --wide "$RUN/base/textures/df3/wide.tga" >/dev/null

# The cloud layer, written for every run because it is one small file and a lane
# that has to remember to generate its own textures is a lane that one day does
# not.
python3 "$HERE/make_test_sky.py" --clouds "$RUN/base/textures/df3/clouds.tga" >/dev/null
# Both rooms are generated. df3_room.bsp used to be a committed copy of this
# generator's output, and the two drifted the moment the generator learned to
# write a light grid: the run kept loading a map without one and the check for it
# failed while the generator's own self-test passed. A generated artifact that is
# also committed is two sources of truth.
#
# df3_smoke.bsp stays committed, because it is not this generator's output - it
# is a deliberately truncated file, and the point of it is to be broken.
if [ "${DF3_SMOKE_LIGHTMAP:-0}" = "1" ]; then
    # The same room, lit by a real lightmap page instead of by white vertices.
    #
    # This closes a subsystem the bench had never executed once: R_LoadLightmaps,
    # the lightmap atlas, the lightmap texture coordinates, and every USE_LIGHTMAP
    # variant the shader generator builds - which is how every real map in the
    # game is lit. The fixture had LIGHTMAP_BY_VERTEX on every surface and an
    # empty lightmap lump.
    #
    # It also makes the map's brightness a number. The ordinary floor is white by
    # design, so "did the map get brighter" runs into 255 and stops; that is
    # exactly where a question about overbright bits ran aground. The lightmap is
    # a flat 32, and the floor's shader draws the lightmap and nothing else, so
    # what comes out is the engine's scaling and nothing else.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/lightmapped --lightmap >/dev/null
elif [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" = "1" ]; then
    # The same room again, lit by an EXTERNAL HDR lightmap: an empty lightmap
    # lump, a floor still pointing at page zero, and maps/df3_room/lm_0000.hdr
    # beside the map.
    #
    # This is not a variant of the lane above, it is the other half of a fork.
    # R_LoadLightmaps splits on whether the lump has anything in it, and the two
    # sides share almost nothing after that: one reads bytes out of the BSP at
    # three per texel, the other decodes Radiance floats and builds an
    # R16G16B16A16_SFLOAT image at EIGHT bytes per pixel. Every map built in the
    # last ten years takes the second path. This bench had only ever taken the
    # first.
    #
    # What it found, on the first real map ever pointed at this engine:
    # vk_generate_image_upload_data allocated its pass-through buffer at four
    # bytes a pixel with the four written into the source, then copied out of it
    # at bytesPerPixel - eight - and read sixteen megabytes past the end of a
    # mapping. A segfault during map load, on a map that works everywhere else.
    #
    # The fixture's lightmap is 1024 square deliberately: the buffer is four
    # megabytes, malloc serves that from mmap rather than the heap, and the
    # second four megabytes of the copy are off the end of it. At 128 square the
    # overrun would land in heap slack, corrupt something quietly, and the lane
    # would pass while the defect was still there.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/lightmapped --lightmap-hdr >/dev/null
elif [ "${DF3_SMOKE_CLOUD:-0}" = "1" ]; then
    # An entity whose refEntity type this renderer has no surface function for.
    #
    # fx_cloudlayer is submitted by CG_Clouds as RT_CLOUDS every frame, and
    # RB_SurfaceEntity has no case for it. The default used to draw
    # RB_SurfaceAxis - three coloured lines from the origin, a developer's
    # orientation aid - which is what "there is an RGB cross floating in the
    # air" was. It now draws nothing and says which type once.
    #
    # The whole default branch was unreachable from this bench until this
    # entity existed, which is why the cross could only be reported from a real
    # map. RT_LATHE reaches the same branch and is live in Jedi Outcast's cgame
    # for the Galak Mech shield, so this covers two.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" --cloud >/dev/null
elif [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    # Seven squares in a column: six packings of the same three physical values
    # and one control with a different roughness.
    #
    # A column rather than a row for the same reason as the other two lanes -
    # the camera is pinned looking down +Y and heights are what fits. Six
    # squares of half-side 11, twenty-four apart, from z 70 down to z -50 at
    # y 200: the lowest edge lands at -61 against a floor at -64, and the
    # highest reaches 0.47 of the view against a vertical field of 0.56. The
    # first arrangement put the bottom square through the floor and it came
    # back at 881 pixels of the 1936 it should have.
    python3 "$HERE/make_test_material.py" "$RUN/base/textures/df3" >/dev/null
    python3 "$HERE/make_test_material.py" --phys "$RUN/base/textures/df3" >/dev/null

    PHYS_PROPS=()
    PHYS_Z=70
    for name in rmo rmos moxr mosr orm orms; do
        python3 "$HERE/make_test_md3.py" \
            "$RUN/base/models/df3/ph_$name.md3" \
            --flat --size 11 --shader "df3/ph_$name" >/dev/null
        PHYS_PROPS+=( --prop "models/df3/ph_$name.md3:200:$PHYS_Z" )
        PHYS_Z=$(( PHYS_Z - 24 ))
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        "${PHYS_PROPS[@]}" >/dev/null
elif [ "${DF3_SMOKE_DEFORM:-0}" != "0" ]; then
    # Four squares, one deformVertexes each, in flat colours because what moves
    # here is the geometry rather than the texture coordinates.
    #
    # DF3_SMOKE_DEFORM=glm builds the same four out of Ghoul2 models instead of
    # MD3s, and that is not a variation for its own sake - it is the experiment
    # that decides where "move and bulge do nothing" lives.
    # ShaderRequiresCPUDeforms answers qfalse - meaning the GPU will do the
    # deform in the vertex shader - ONLY for tess.vbo_model && surfType ==
    # SF_MDX, which is Ghoul2. An MD3 prop is told the CPU will do it instead.
    # So the same four materials on the two kinds of model run down two
    # different implementations of the same keyword, and comparing them says
    # which one is broken rather than that something is.
    DEFORM_EXT=md3
    if [ "${DF3_SMOKE_DEFORM}" = "glm" ]; then
        DEFORM_EXT=glm
    fi

    for name in ref wave move bulge; do
        if [ "$DEFORM_EXT" = "glm" ]; then
            python3 "$HERE/make_test_glm.py" \
                "$RUN/base/models/df3/df_$name.glm" \
                --shader "df3/df_$name" \
                --model-name "models/df3/df_$name.glm" >/dev/null
        else
            python3 "$HERE/make_test_md3.py" \
                "$RUN/base/models/df3/df_$name.md3" \
                --flat --frames "${DF3_SMOKE_DEFORM_FRAMES:-1}" \
                --size 14 --shader "df3/df_$name" >/dev/null
        fi
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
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
        "$RUN/base/textures/df3" >/dev/null

    for name in ref scroll rotate stretch scale; do
        python3 "$HERE/make_test_md3.py" \
            "$RUN/base/models/df3/tc_$name.md3" \
            --flat --size 14 --shader "df3/tc_$name" >/dev/null
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --prop models/df3/tc_ref.md3:200:60 \
        --prop models/df3/tc_scroll.md3:200:30 \
        --prop models/df3/tc_rotate.md3:200:0 \
        --prop models/df3/tc_stretch.md3:200:-30 \
        --prop models/df3/tc_scale.md3:200:-60 >/dev/null
elif [ "${DF3_SMOKE_VERTCOLOR:-0}" = "1" ]; then
    # RG-14. Four model stages whose colour lives in the VERTEX COLOUR, in front
    # of a backdrop, and one control that does not.
    #
    # The materials and what each level is are in df3_smoke.shader; the check is
    # at the bottom of this file. The geometry is arithmetic, and it is the same
    # arithmetic the transparency lane sets out: the player stands at y 0 with
    # his eye near z -14 and looks down +Y, so a thing at height z and distance y
    # sits at ( z + 14 ) / y of the view from the centre.
    #
    # Backdrop: half 110 at y 240, so it reaches 0.52 up and 0.46 across. Squares:
    # half 11 at y 180 and 26 apart, at z -33 -7 19 45, so the highest reaches
    # 0.39 and the lowest stops at -0.17 - inside the backdrop on every side,
    # which is the point. A square blended or discarded against the floor or the
    # sky would be measuring where it is rather than what its colour did.
    #
    # 0.39 is known to be inside the vertical field rather than assumed: the
    # tcMod lane's top square reaches 0.44 and is measured every run.
    #
    # 26 apart with a half of 11 leaves four units of backdrop between
    # neighbours, about 17 pixels at 1280x720, so no two squares touch and a
    # level belongs to exactly one of them.
    #
    # --flat: one frame, no shift, no seam. A level is only an exact number if
    # the square is in the same place in every frame.
    for pair in "back:110" "ident:11" "vertex:11" "oneminus:11" "alpha:11"; do
        name="${pair%%:*}"
        half="${pair##*:}"
        python3 "$HERE/make_test_md3.py" \
            "$RUN/base/models/df3/vc_$name.md3" \
            --flat --size "$half" --shader "df3/vc_$name" >/dev/null
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --prop models/df3/vc_back.md3:240:0 \
        --prop models/df3/vc_ident.md3:180:-33 \
        --prop models/df3/vc_vertex.md3:180:-7 \
        --prop models/df3/vc_oneminus.md3:180:19 \
        --prop models/df3/vc_alpha.md3:180:45 >/dev/null
elif [ "${DF3_SMOKE_TRANSPARENCY:-0}" = "1" ]; then
    # A backdrop of a known colour with three translucent squares in front of
    # it, each at a different height so no two overlap each other.
    #
    # The geometry is arithmetic rather than taste. The player stands at y 0 and
    # looks down +Y with his eye near z -14; the backdrop is at y 240 with a
    # half-side of 90, and the squares are at y 180 with a half-side of 16,
    # offset in z by -30, 0 and +30. Divide each extent by its distance and the
    # squares reach 0.33 of the view from the centre while the backdrop reaches
    # 0.43, so every square is inside it ON SCREEN with room to spare - which is
    # the point. A translucent surface blended against the sky or against the
    # floor would be measuring where it is rather than how it blends.
    #
    # The backdrop's own bottom edge is below the floor and clipped by it. That
    # is checked too: the lowest square stops at -0.18 of the view and the floor
    # cuts the backdrop at -0.21, so the square still has something behind it.
    #
    # --flat is what makes the numbers exact: one frame, no shift, no seam. The
    # ordinary square is somewhere else in each of its two frames, and a blend
    # result between two surfaces that move is not a number.
    for pair in "backdrop:90" "add:16" "blend:16" "filter:16"; do
        name="${pair%%:*}"
        half="${pair##*:}"
        python3 "$HERE/make_test_md3.py" \
            "$RUN/base/models/df3/trans_$name.md3" \
            --flat --size "$half" --shader "df3/trans_$name" >/dev/null
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --prop models/df3/trans_backdrop.md3:240:0 \
        --prop models/df3/trans_add.md3:180:30 \
        --prop models/df3/trans_blend.md3:180:0 \
        --prop models/df3/trans_filter.md3:180:-30 >/dev/null
elif [ "${DF3_SMOKE_SOFTPARTICLES:-0}" = "1" ]; then
    # Soft particles, measured as arithmetic rather than as an impression.
    #
    # The obvious fixture is one translucent square crossing the floor, so that
    # the hard line becomes a gradient. It is also the wrong one: a gradient is
    # awkward to assert on, the band it covers depends on how big the floor slab
    # is, and "looks soft" is satisfied equally well by a square that was never
    # drawn at all.
    #
    # So: three identical translucent squares and one opaque backdrop, and the
    # only thing that differs between them is how far in front of the backdrop
    # each one stands - 96, 48 and 32 units. The fade is
    # clamp( distance / r_softParticleScale ), so at a scale of 64 the three come
    # out at 1.0, 0.75 and 0.5 of their alpha, and the material says what that
    # means on screen: white at a quarter alpha over a 0.4 backdrop is
    # 0.4 + 0.15 * k, which is 140, 130 and 121 out of 255 - truncated, not
    # rounded; see the check.
    #
    # Three numbers in a known order, predicted before the run. A fade that reads
    # the depth of the wrong thing does not land on them; one that never runs
    # leaves all three at 140; and the far square is its own control, because at
    # 96 units it is past the scale and must NOT move.
    #
    # Two things about the numbers themselves. The distances are chosen so that
    # 0.4 + 0.15 * k lands away from a half - 121.4, 130.7, 140.25 - because a
    # level that rounds on the boundary makes the lane flake on the last bit of
    # the framebuffer. And the squares grow with distance so that all three cover
    # about the same number of pixels, or the counts below would be asserting the
    # perspective as well as the effect.
    #
    # The heights are fitted to a measured run rather than derived. The single
    # player camera looks slightly downward and sits behind the player, so where
    # a given world offset lands on screen is not something to work out on paper;
    # what was worked out on paper twice put two of the squares on top of each
    # other, and the overlap blended to a fourth level that belonged to neither.
    python3 "$HERE/make_test_md3.py" \
        "$RUN/base/models/df3/trans_backdrop.md3" \
        --flat --size 90 --shader "df3/trans_backdrop" >/dev/null

    for triple in "far:11" "mid:13" "near:14"; do
        name="${triple%%:*}"
        half="${triple##*:}"
        python3 "$HERE/make_test_md3.py" \
            "$RUN/base/models/df3/soft_$name.md3" \
            --flat --size "$half" --shader "df3/trans_blend" >/dev/null
    done

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --prop models/df3/trans_backdrop.md3:280:0 \
        --prop models/df3/soft_far.md3:184:38 \
        --prop models/df3/soft_mid.md3:232:4 \
        --prop models/df3/soft_near.md3:248:-43 >/dev/null
elif [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    # The pool stood on its end, leaning back, and low enough that the floor's
    # bands show through it. See the note over FALL_Y_BOTTOM in make_test_bsp.py
    # for why each of those three is load-bearing.
    python3 "$HERE/make_test_material.py" --pool "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/pool_floor \
        --fall "${DF3_SMOKE_FALL_SHADER:-df3/waterfall}" >/dev/null

elif [ "$LANE_HAS_POOL" = "1" ]; then
    # A pool over the floor: a horizontal quad marked as water, hanging 96 units
    # above the floor and 320 units across, so the floor is visible both THROUGH
    # it and AROUND it in the same frame.
    #
    # That arrangement is the whole design. Depth attenuation, foam at the edge
    # and refraction are all differences between water and no water, and a
    # difference measured against another frame measures the camera as well - a
    # lesson this bench has already paid for twice (see the fog stage). Here the
    # control is in the picture.
    #
    # This lane exists BEFORE the effect it will measure. Right now it asserts
    # what the old path draws - one flat blue at half alpha over a white floor -
    # and that is the point: it is the A side, and a lane written after the
    # feature has nothing to compare against but itself.
    python3 "$HERE/make_test_material.py" --pool "$RUN/base/textures/df3" >/dev/null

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
    #
    # This room has no walls. It is a floor, a pool and open space, and every
    # other water lane is right not to want more than that - but a screen-space
    # reflection can only find what was DRAWN, and a ray leaving a horizontal
    # surface leaves into nothing here. Measured before this was added: the march
    # ran its full length or left the frame on every fragment of the pool, and
    # turning it on changed exactly nought pixels.
    #
    # The patch is the fixture's own curved surface, which stands across the far
    # end and rises out of the water - the shape a bank or a rock has on a real
    # map, and the thing a river actually reflects.
    #
    # WALLS, and they come out of the sky slot wearing an ordinary material.
    #
    # --sky builds four vertical quads around the room; whether they are SKY is
    # decided by the material's surfaceparm and not by the BSP, so the same
    # geometry with the striped pool material on it is four solid walls. That is
    # the whole change - no new surface type, no second overlay quad, and the
    # room finally has something standing up in it.
    #
    # Two other shapes were tried first and both are worth writing down. The
    # fixture's patch stands across the middle of the frame, where the crosshair
    # pair - which every lane runs - compares two frames: the crosshair is white
    # and so is the patch, and the pair came back with four hundred pixels of
    # difference where it wants three thousand. The canopy shares the overlay
    # quad with the water, so asking for both gives a room with a canopy and no
    # pool at all.
    #
    # Striped rather than plain, and that is the point of choosing this material:
    # a reflection of one flat colour is one flat colour whatever the ray does,
    # and a check on it cannot tell a working march from a broken one.
    if [ "${DF3_SMOKE_WATERMIRROR:-0}" = "1" ]; then
        python3 "$HERE/make_test_material.py" --wall "$RUN/base/textures/df3" >/dev/null
        SKY_ARGS+=( --sky df3/wall )
    fi

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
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
    python3 "$HERE/make_test_material.py" --beam "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/lit_floor --canopy df3/canopy >/dev/null

elif [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ] || [ "${DF3_SMOKE_PROFILE:-0}" = "1" ]; then
    # THE SHADOW LANE'S ROOM, AND FOR ITS FIRST REASON ONLY: a floor that can be
    # lit at all.
    #
    # The default room's floor is df3/smoke, whose only stage is
    # "map $whiteimage", and FindLightingStage skips a stage whose image is the
    # white image - so every surface in it has lightingStage -1, no surface ever
    # enters a dynamic light's list, and a lamp switched on over it changes
    # nothing. This lane was written against that room first and its three
    # frames came back BYTE-IDENTICAL, including the one with the lamp turned
    # off, which is exactly what the control shot exists to catch. It caught it.
    #
    # The canopy comes with it, and here it is not about shadows: it is a second
    # surface at a different distance, so the frame has fragments in more than
    # one depth slice of the grid. A scene entirely at one depth would exercise
    # one row of clusters and call it a grid.
    python3 "$HERE/make_test_material.py" --beam "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/lit_floor --canopy df3/canopy >/dev/null

elif [ "${DF3_SMOKE_LIGHTVOLUME:-0}" = "1" ] || [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    # The same overlay quad as the pool, wearing a light beam instead of water.
    #
    # A hand-built beam is what retail maps carry under every lamp, and it is
    # what volumetric fog replaces - on a map with both, the room is lit twice.
    # The renderer recognises one by what the material does rather than by its
    # name; this lane is the check that the recognition works and that dropping
    # it drops exactly it.
    #
    # The floor is the banded one, and that is not decoration: the beam is
    # ADDITIVE, so over the fixture's usual white floor it is white whether it
    # was drawn or not. The dark bands are where it can be seen.
    #
    # The shadow lane above has its own copy of this floor, and the finding that
    # put it there is worth keeping: THE DEFAULT ROOM CANNOT BE LIT. Its floor is
    # df3/smoke, whose only stage is "map $whiteimage", and FindLightingStage
    # skips a stage whose image is the white image - deliberately, because a
    # white image carries no detail to light. So the default room has
    # lightingStage -1 on every surface, no surface ever enters a dynamic light's
    # list, and the per-pixel light path had executed zero draws in every
    # automated run this project had ever made.
    python3 "$HERE/make_test_material.py" --beam "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --shader df3/beam_floor --lightvolume df3/beam >/dev/null

elif [ "${DF3_SMOKE_MSAA:-0}" = "1" ]; then
    # The default room with an ALPHA-TESTED SHEET standing in front of the
    # camera.
    #
    # It is here for alpha to coverage, which is the other half of this lane,
    # and it is the first alpha-tested surface this bench has ever drawn: not
    # one material in the fixture and not one in the shipped assets said
    # alphaFunc, so frag_spec_data.alpha_test_func was zero for every pipeline
    # ever built here and the shader permutation that discards a fragment on its
    # alpha had never been compiled at all.
    #
    # THE WATERFALL QUAD AND NOT THE CANOPY, and that was measured rather than
    # chosen. The canopy hangs over the room facing down, and from anywhere the
    # camera can stand it is either far above the frustum or edge-on: with
    # culling switched off to see it at all it came back as NINETEEN pixels in a
    # single row across the horizon. The fall quad stands 110 units in front of
    # the spawn, 160 wide and 58 tall, which is what the waterfall lane
    # photographs - and a diagonal cut across a surface that size is an edge
    # long enough to measure.
    #
    # The floor stays the default one. What this lane measures is edges, the
    # room already has plenty, and a lane that changed its floor as well would
    # be re-measuring the sample-count check against a scene it had never been
    # measured against.
    python3 "$HERE/make_test_material.py" --alphacut "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --fall df3/alphacut >/dev/null

elif [ "${DF3_SMOKE_AO:-0}" = "1" ]; then
    # FOUR SOLID WALLS, because occlusion is a statement about geometry and this
    # room had none standing up in it.
    #
    # This is the fixture defect that made the lane green on a picture of
    # nothing. The default room is a floor, a skybox and open space, and the
    # shot named df3_ao_wall - "facing a wall, close enough that it fills the
    # frame" - was facing a SKY face. Sky writes the far plane, the shader takes
    # its early branch there and answers one without searching, and so the check
    # that an unoccluded surface reads exactly one was reading back the constant
    # the shader had just written. 146944 of 146944 pixels, every run, whatever
    # the rest of the shader did.
    #
    # The corner shot had the same hole from the other side: the floor ran out
    # at the horizon and the sky began, and a floor that meets the sky has
    # nothing to be occluded BY. Both frames of the radius pair came back at 253
    # and the difference between a radius of one and a radius of eight was a
    # tenth of a level - which reads as "the march finds no horizons" and is
    # really "there is nothing in this room to find".
    #
    # --sky with an ordinary material is the fixture's own trick for this, and
    # the mirror lane already leans on it: the four quads are built either way,
    # and whether they are SKY is decided by the material's surfaceparm. So the
    # same geometry wearing df3/wall is four walls, a real floor-to-wall
    # junction all the way round, and a surface the camera can stand square to.
    python3 "$HERE/make_test_material.py" --wall "$RUN/base/textures/df3" >/dev/null

    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --sky df3/wall >/dev/null

elif [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    # The same room with one piece of furniture in it. See the note above
    # INMAP_STEP for what the two shots of it are for; the model is the
    # fixture's own animated square, which is cyan and nothing else here is.
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" \
        --prop models/df3/anim.md3 >/dev/null
else
    python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room.bsp" >/dev/null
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
python3 "$HERE/make_test_bsp.py" "$RUN/base/maps/df3_room2.bsp" \
    --shader textures/df3/wide --sky textures/df3/sky \
    "${FOG_ARGS[@]}" >/dev/null

# Movement, as a number rather than as a picture.
#
# This lane could not have existed a day ago: the fixture's only brush was the
# room's own volume marked solid, so the player stood inside solid and could not
# move at all. See make_test_bsp.py's brushsides(). With a floor under him he
# walks and jumps, and the first thing worth asking is how high.
#
# Single player integrates movement once per rendered frame with that frame's
# own duration as the step - pml.msec in bg_pmove.cpp, clamped to [1, 200] and
# not divided into anything smaller. pmove_fixed and pmove_msec, which exist in
# the multiplayer branch to cut the interval into fixed steps, are not in this
# tree at all. A jump is the sharpest symptom: gravity is subtracted once per
# step, so a different number of steps between leaving the floor and coming back
# gives a different apex.
#
# The trajectory is read from the game rather than from the console. The first
# version of this lane asked for "viewpos" once a frame, and that answer is the
# third-person CAMERA - rounded to whole units, damped towards the player over
# real time, and only produced on the frames the console buffer got to run. It
# was enough to see that the apex moves and not enough to measure by.
#
# g_moveTrace prints the player's own origin and velocity once per server frame,
# with the length of the step that produced them. Every step, full precision,
# nothing between the simulation and the number.
#
# THE MEASUREMENT IS A FALL, not the jump, and that is the second version of
# this lane. A jump looked like the sharpest symptom and is the wrong
# instrument: force jump keeps assigning the vertical velocity for as long as
# the key is held, and this script holds it for three FRAMES - which is 15 to 66
# milliseconds on an idle machine and 100 to 220 on a busy one. So the input
# itself changed with the frame rate, and the apex came back bimodal: 12.54,
# 10.45, 12.63, 10.63, 10.45 on five identical runs.
#
# A fall has no input in it at all. The player is put in the air and gravity is
# integrated until he lands, so what is measured is the integration and nothing
# else.
#
# Two numbers come out and the IMPACT SPEED is the one to read. The distance is
# fixed by the room, so how fast he is going when he arrives is a property of
# the integration and of nothing else. Measured:
#
#   pmove_fixed 0, idle:     -615.2, -611.2   (73 and 64 steps)
#   pmove_fixed 0, loaded:   -574.4, -600.8   (10 and 11 steps)
#   pmove_fixed 1, idle:     -616.0, -619.2   (126 and 135 steps)
#   pmove_fixed 1, loaded:   -615.2, -619.2   (92 and 81 steps)
#
# Ten integration steps for a whole fall is what a busy machine gives, and Euler
# with a step that size arrives seven per cent slow. With fixed steps the
# loaded runs land on the idle numbers.
#
# The duration is reported too but is the weaker number: under load the fixed
# path also hits the 200 ms arrears clamp in Pmove, which discards simulated
# time, so the fall covers fewer milliseconds without the trajectory being any
# different. The speed at the floor does not care how many milliseconds the
# simulation decided to run.
#
# The jump is still here, after the fall, and still gates - but on "he left the
# ground", not on how high.
if [ "${DF3_SMOKE_MOVE:-0}" = "1" ]; then
    {
        # ON A FIXED CLOCK, AND THE NOTE BELOW ALREADY KNOWS WHY.
        #
        # It records that the airborne-step count was reading the load average -
        # twelve steps here, ten here again, eight on the user's machine - and
        # answers that by lowering the bar to two. Two is not low enough. On a
        # sweep dealing twelve lanes onto twenty-four cores instead of
        # twenty-two, the whole fall came back as ONE step of 198 ms, and the
        # impact speed with it: the last sample before landing was taken 198 ms
        # early, so a fall that arrives at 620 units a second was measured at
        # 478 and the lane called it the wrong gravity.
        #
        # A server step is a frame, and a frame is however long the machine took.
        # fixedtime 33 makes it 33 ms of game time whatever it took, so the
        # ~500 ms fall is about fifteen steps on any machine and the last sample
        # lands where the arithmetic in the note expects it.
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
    } > "$RUN/base/df3_move.cfg"
    INMAP_STEP+=( +exec df3_move.cfg +wait 260 )
fi

# Last of all the in-map steps, so that nothing this lane borrows is measured
# after four hundred frames of it.
if [ "${DEBUGVIEWS_CFG:-0}" = "1" ]; then
    INMAP_STEP+=( +exec df3_debugviews.cfg +wait 400 )
fi

# Retail data, for a run that is a diagnosis rather than a check.
#
# Everything this bench draws is generated, and the second entry in the blind
# spot list says why that matters: a fixture without variety measures nothing
# beyond itself. The character path is the sharpest case. The generated .glm has
# one skin with one part, so the renderer's skin HANDLE and the configstring
# INDEX are both 1 - the two numbering spaces agree by accident, which is
# precisely why passing one where the other belongs survived for years and could
# not be seen from a picture here.
#
# DF3_SMOKE_EXTRA_BASE names directories - colon separated - whose contents are
# copied over the fixture's base/ before the run. Nothing from them is committed
# and nothing here goes looking for them: a retail install is not redistributable
# and must not enter this repository. Point it at an unpacked copy in /tmp when
# there is a question only real data can answer, and leave it unset otherwise, so
# the lane list stays runnable on a machine that owns no copy of the game.
#
# This is deliberately dumb - a copy, not a search path - because the thing being
# tested is what the engine does with the files, and an extra layer between the
# files and the engine is one more thing that can be wrong.
# DF3_SMOKE_CDPATH names a directory the ENGINE searches beside the run's own,
# and it is the way a retail install gets onto this bench without a copy of it
# being made.
#
# fs_cdpath is not a bench invention - it is the second search root the Quake
# filesystem has always had, added in FS_Startup BEFORE fs_basepath, which means
# the run's own base wins every collision and the retail one supplies what the
# run has not got. That ordering is the whole reason this is better than the
# copy below for a whole install: the fixture's materials, its interface files
# and its manifest stay in front, and a retail map arrives with its own textures,
# its own models and its own scripts behind them.
#
# NOTHING IS COPIED AND NOTHING IS COMMITTED. A retail install is not
# redistributable; it is read where it lies and the run directory never contains
# a byte of it. Two gigabytes copied per lane would also be two gigabytes copied
# per lane.
#
# It expects the directory ABOVE base - the GameData folder - because that is
# what fs_cdpath means to the engine. A retail install whose assets were
# unpacked into base/assets0 .. base/assets3 is four game directories rather
# than one and the engine will read none of them; make one directory of symbolic
# links out of the four and point this at its parent.
#
#   DF3_SMOKE_CDPATH=/root/retailfs/jka DF3_SMOKE_MAP=yavin1 \
#   DF3_SMOKE_DISPLAY=:70 tools/verify/smoke_headless.sh BUILD_DIR
RETAIL_STEP=()
if [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    if [ ! -d "$DF3_SMOKE_CDPATH" ]; then
        echo "DF3_SMOKE_CDPATH names $DF3_SMOKE_CDPATH, which is not a directory" >&2
        exit 2
    fi
    RETAIL_STEP=( +set fs_cdpath "$DF3_SMOKE_CDPATH" )
    echo "engine search path also: $DF3_SMOKE_CDPATH"
fi

if [ -n "${DF3_SMOKE_EXTRA_BASE:-}" ]; then
    IFS=':' read -r -a EXTRA_DIRS <<< "$DF3_SMOKE_EXTRA_BASE"
    for extra in "${EXTRA_DIRS[@]}"; do
        [ -n "$extra" ] || continue
        if [ ! -d "$extra" ]; then
            echo "DF3_SMOKE_EXTRA_BASE names $extra, which is not a directory" >&2
            exit 2
        fi
        cp -r "$extra"/. "$RUN/base/"
        echo "extra base data: $extra"
    done
fi

# Everything above builds a game directory out of loose files, and every run so
# far has read it that way. A pk3 is a zip, and it is how the retail assets
# arrive and how every downloaded mod arrives - so the archive half of the
# filesystem was outside this bench entirely: FS_LoadZipFile, the per-pack hash
# table, the pak branch of FS_FOpenFileRead, unzReadCurrentFile in FS_Read and
# the pk3 case of FS_Seek had never executed here once.
#
# DF3_SMOKE_PK3 packs the fixture and deletes what it packed, so there is no
# loose file left to fall back to. The run either reads through the archive or
# it fails, which is the only arrangement worth having: a fixture that keeps
# both copies proves nothing, because the directory branch comes first in the
# search path and would serve every read.
#
# The manifest is written first and packed with the rest. Since AST-27 (21.09)
# it is the engine's probe for "is any of our data here", and a manifest
# written at the end, from a base/ whose payload is already inside the
# archive, lists nothing: an empty file, which reads as a missing one, and the
# engine refused to start. smokepak and internalpak were red from that day
# until the sweep of 23.09 found them. Written here, it describes the payload
# and is itself read through the archive, which is what a packed install is.
if [ "${DF3_SMOKE_PK3:-0}" = "1" ]; then
    if [ "${DF3_SMOKE_MANIFEST:-0}" = "0" ]; then
        python3 "$HERE/../package/manifest.py" "$RUN/base"
    fi
    python3 "$HERE/make_pk3.py" "$RUN/base" "$RUN/base/df3_fixture.pk3" >/dev/null
fi

# Extra cvars, as "name=value name=value". This exists for A/B runs: two passes
# of the same fixture that differ by one setting, compared pixel for pixel. The
# cubemap sky was landed that way, and the comparison is what showed that five
# of its six faces were rotated - the fixture's camera looks along +Y, which is
# the one face the two code paths already agreed about, so every assertion in
# this file passed on a sky that was wrong everywhere else.
#
# Note that a latched cvar only takes here because it is set on the command
# line before the renderer starts.
# Tearing the renderer down before anything has been loaded.
#
# The lane above restarts with a map up, and it crashes. Four things have been
# ruled out by running it without them - the validation layer, PBR, the present
# mode, and destroying the instance and surface - so the next question is whether
# the crash needs a world at all. If it happens here too, nothing about the map,
# its models, its lightgrid or the screen wipe can be the cause, and the search
# is over a much smaller piece of code. If it does not, the difference between
# the two lanes is the answer.
#
# DF3_SMOKE_VIDRESTART=menu, and it is a separate word rather than a second lane
# because it is the same question asked in one fewer place.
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
#
# There is a save on the disk by now - this lane just wrote one - so the list
# has a row and the keyboard lands on it, which is what asks for the thumbnail.
#
# Both games run this and they are expected to answer differently: Outcast
# writes a shot into every save and Academy writes none, so the same two clicks
# are a check that the picture appears in one and that nothing pretends to in
# the other. Neither half means anything without the other: a client that never
# looked would pass the Academy half, and one that showed the previous row's
# picture would pass the Outcast half.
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
    } > "$RUN/base/df3_thumb.cfg"
fi

if [ "${DF3_SMOKE_FRONTMENU:-0}" = "1" ]; then
    {
        echo "wait 40"
        echo "inspector_text title"
        echo "inspector_text map_yavin1"
        echo "wait 10"

        # QUIT ASKS, AND NO IS AN ANSWER - two clicks, because one of them
        # proves nothing on its own.
        #
        # A row that opened the dialog and a row that quit outright are the same
        # picture for one frame, and the run ends either way; the difference is
        # whether the engine is still there afterwards. So: click Quit, the
        # dialog has to be up; click No, the front screen has to be back, and
        # the rest of this lane has to still run. A client that quit on the
        # first click loses everything after it, which is the loudest possible
        # failure and the point.
        echo "inspector_click quit"
        echo "wait 20"
        echo "inspector_text quit_now"
        echo "inspector_click back"
        echo "wait 20"
        echo "inspector_text quit_now"
        echo "wait 10"

        # And out of the way. Everything after this in the run photographs a
        # SCENE, and the front menu covers the screen - the sky checks came back
        # saying every face was the wrong one, which is what a menu drawn over
        # them looks like to a check that counts colours.
        #
        # CLEARED, and the engine puts it straight back - because a client with
        # nothing else on screen has the front menu up, which is what a front
        # menu is. There was a switch to turn that off while two interfaces
        # existed; there is one now, and this is the state the rest of the run
        # is in anyway.
        echo "set cl_rmlMenu \"\""
        echo "wait 20"
    } > "$RUN/base/df3_front.cfg"

    MENU_RESTART_STEP+=( +exec df3_front.cfg +wait 60 )
fi


SET_STEP=()

# A COLOUR NOBODY WOULD GET BY ACCIDENT, in Outcast, from the command line.
#
# The player's blade takes its colour from a setting now instead of from a line
# in ClientSpawn, and the spawn is what reads it - so the setting has to be in
# place before the map loads, which means here rather than in a config the run
# executes.
#
# Purple because the fall-back is blue and the default is blue: a spawn that
# ignored the setting entirely, and one that failed to read the name, both come
# out blue, and either would pass against any colour that is not this one.
if [ "$GAME_ID" = "jo" ]; then
    SET_STEP+=( +set g_saber_color purple )
fi

if [ "${DF3_SMOKE_NO_UPLOAD_QUEUE:-0}" = "1" ]; then
    SET_STEP+=( +set r_uploadQueue 0 )
fi
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    SET_STEP+=( +set r_bloom 1 +set r_DynamicGlow 1 +set r_ext_supersample 1
                +set r_cubeMapping 1 +set r_softParticles 1 )
fi

# THE CAMPAIGN'S TWO NUMBERS CANNOT BE SET FROM HERE, and that is worth writing
# down rather than discovering twice.
#
# tiers_complete and tier_storyinfo are CVAR_ROM: only the game module writes
# them, through the forcing Cvar_Set. A +set on the command line does not
# survive either - Cvar_Get on a ROM name whose value came from the user forces
# it back to the engine's default, which is what that branch is for.
#
# So this lane proves what a fresh campaign proves: the hub finds the tier maps
# on the disk, opens on the first tier because nothing is recorded, and offers
# no way onward because there is no campaign file. The marking of finished
# missions, the story ranges and the file format are decided in
# src/core/campaign.cpp and asked directly by tests/campaign_test.cpp,
# which can hand them any two strings it likes.
# THE SAME SCREEN, CONVERTED.
#
# tools/ui/menu2rml.py turns the fixture's own mainMenu into an RML document and
# a stylesheet, and the lane photographs the result.
#
# WHAT THIS LANE USED TO BE, and why it is smaller. It took the picture TWICE -
# once drawn by the old menu system and once by the document - and required the
# two to be the same file but for the old cursor and a one-pixel seam at every
# edge. That is the only claim that means anything about a converter, and it is
# gone with the thing it compared against: there is no second painter left to
# ask. The arithmetic the converter does is still checked, in its own selftest,
# which the tests stage runs.
#
# What is left here is what can still be asked of a running engine: the
# converted document loads, shows, and paints the fill the menu file asked for,
# in the place the menu file put it. A converter that produced an empty document
# passes none of that.
if [ "${DF3_SMOKE_RMLMENU:-0}" = "1" ]; then
    mkdir -p "$RUN/base/rml"
    python3 "$HERE/../ui/menu2rml.py" "$RUN/base/ui/df3_smoke.menu" \
        --strict \
        --out-rml "$RUN/base/rml/mainMenu.rml" \
        --out-rcss "$RUN/base/rml/mainMenu.rcss" || {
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
    } > "$RUN/base/df3_rmlmenu.cfg"

    INSPECTOR_STEP=( +exec df3_rmlmenu.cfg +wait 120 )
fi

# The icon sheets, on screen and asked where they landed.
#
# Two sheets and two questions. A colour icon is a picture and has to arrive
# whole and in the right place inside the sheet - a sprite rectangle a few texels
# out draws the neighbouring icon, or half of two. A shape icon is a distance
# field and has to arrive as a SHAPE with the colour the style sheet gave it,
# which is a different failure: a field sampled as a picture still draws
# something, and what it draws is a grey smear in the right rectangle.
#
# So the frame is asked for pure colours by name and told which box each one has
# to be inside. The document tints its four shape icons green, magenta, yellow
# and cyan, none of which appears anywhere else on this screen.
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
    } > "$RUN/base/df3_icons.cfg"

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
        #
        # The engine draws the pointer, so every frame comparison in this lane
        # contains it, and where it starts is rml_spaceW * 0.5 - a FLOAT, 426.66
        # on this bench. A lane that moves the pointer can only put it back at
        # an integer, because a mouse event carries whole pixels, and 426
        # against 426.66 is a cursor drawn one column over: 102 pixels in a
        # check that allows none outside its band. Measured, on the first
        # version of this.
        #
        # So it is homed against the clamp and re-centred to the integer here,
        # once, before anything is photographed. Every frame after this has the
        # cursor in the same place, including the ones taken after the excursion
        # below.
        echo "in_pushmouse -4000 -4000"
        echo "wait 5"
        echo "inspector_point centre"
        echo "wait 5"

        # The interface before the screen exists, which is what escape has to
        # bring back.
        echo "screenshot_tga df3_set_before"
        echo "wait 20"

        # In through the front door. The settings screen is reached the way a
        # person reaches it - a main menu, and a row on it - rather than by
        # naming the document, because "can this screen be got to" is a
        # separate question from "does this screen work" and only one of them
        # was being asked.
        # THE SCREEN ARRIVES, rather than appearing. And it is caught in
        # flight, which needs the fade slowed down first.
        #
        # 1600 milliseconds is not a taste: it is the only way this can be
        # asserted without knowing how long a frame takes. At the shipped 120 a
        # sample two frames in lands anywhere between "not started" and "over",
        # depending on what else the machine is doing - the third check this
        # week that would have reported machine load rather than a defect.
        # Slowed down, five frames is a fifth of the way through even if every
        # frame takes fifty times as long as it should.
        #
        # Sampled TWICE for the same reason the mouse owner is: one number
        # proves nothing. Mid-flight has to be under one and settled has to be
        # exactly one, and a fade that never runs gives one twice.
        # THE SETTINGS SCREEN rather than the front one, and the reason is
        # that the front one is already there. A client with nothing else on
        # screen has the front menu up - it is put there every frame - so
        # asking for it is asking for what is showing, nothing opens, and a
        # fade that never ran reads as a fade that finished. This document is
        # not up, so opening it is an opening.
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
        #
        # Disconnecting clears the setting; the client's own "force the menu up"
        # sets it back to the front screen on the very next frame, and that
        # frame is inside the fade. So the request arrives while the document it
        # names is still on screen fading out.
        #
        # It was dropped. The client kept the name of the screen that was
        # leaving and compared the request against it - "that is already up, do
        # nothing" - so the fade ended with nothing on screen and nothing that
        # would ever put anything there. What the player saw was the bare
        # console, because a disconnected client with no interface draws it full
        # screen. Reported as "quitting to the menu drops you into the old
        # console", and reproduced here in three lines.
        #
        # FIVE FRAMES, not more: the request has to land inside the fade, and
        # the fade is 1600 milliseconds at this point precisely so that a slow
        # frame cannot push it out the other side.
        echo "set cl_rmlMenu \"\""
        echo "wait 5"
        echo "set cl_rmlMenu rml/main.rml"
        echo "wait 260"
        echo "inspector_rect goto_settings"
        echo "wait 10"

        # WHO HAS THE POINTER ON THE FRONT SCREEN, which is the screen the
        # answer was never asked about.
        #
        # It was asked on the settings screen and in a map, the two answers
        # differed, and the check passed for a fortnight while the main menu -
        # the first thing anybody sees - had no cursor and no clicks at all.
        # The client decided ownership on "a screen is up AND it has a settings
        # list on it", and the front screen has no list, so the pointer stayed
        # with the game behind it.
        #
        # A screen with no settings on it is the whole point of asking here: the
        # front menu, the save list and the datapad are all that shape, and one
        # question on one of them covers the rule rather than the screen.
        echo "mouseowner mainmenu"
        echo "wait 5"

        # AND THE POINTER WALKED ONTO A ROW AND CLICKED IT, THROUGH SDL.
        #
        # This is BEN-49, and it is the half of the mouse this bench has never
        # had. inspector_click calls the RmlUi context directly: it covers the
        # hit test and everything under it, and none of the routing above -
        # CL_MouseOwner, CL_RmlWantsMouse, the pointer the engine draws. UI-60
        # lived in the tree for five days inside exactly that gap and was
        # reported from a real build instead.
        #
        # inspector_point aims and IN_PushMouseDelta delivers: the motion goes
        # into SDL's own queue and comes back out of SDL_PollEvent, so the
        # translation, Sys_QueEvent, CL_MouseEvent and CL_RmlMouseMove all run
        # the way they do for a person.
        #
        # HOMED FIRST, against the clamp. The event carries a relative delta -
        # that is what SDL sends and what the interface accumulates - so
        # "somewhere known" means pushing further than the document is wide and
        # letting Com_Clamp stop it at the corner. Then the aim is a delta from
        # a number both sides agree on.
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
        #
        # Asked of the DOCUMENT rather than of the log, because "the right file
        # was opened" and "the right screen is on the screen" are two claims and
        # only the second one matters. The two games' menus differ in their
        # title and in the map their first row starts, so both are read back.
        echo "inspector_text title"
        echo "inspector_text map_yavin1"
        echo "inspector_text map_kejim_post"
        echo "inspector_text goto_character"

        # WHAT WENT WRONG, on the screen you land on afterwards.
        #
        # An error drops the player to the front menu and leaves the reason in
        # com_errorMessage; the old interface popped a dialog to say it and the
        # new one said nothing, so every dropped map since the front menu moved
        # has looked like the game deciding to go back on its own.
        #
        # The message is SET here rather than caused, because what is being
        # checked is the screen: an engine that fills that cvar on a drop is
        # older than this bench. The angle bracket is not decoration - the text
        # is a printf from anywhere in the engine and inner RML is markup, so a
        # message with a tag in it would take the rest of the screen with it.
        # NO FADE for the length of this block, and put back afterwards.
        #
        # This costs nothing that is measured and it is not a convenience: a
        # screen that is leaving is held for the whole fade and NOTHING else
        # happens until it has gone, so with the fade at 1600 milliseconds the
        # close begun on one line was still running four lines later and every
        # answer below arrived one block late - the first probe read a screen
        # that was not up yet and printed "no document is up", the second read
        # the message the first was meant to read, and "said once" was never
        # asked at all. The lane still passed the first require, which is the
        # nastier half: a late answer is a right answer to the wrong question.
        echo "set cl_rmlFade 0"
        echo "wait 10"

        # CLEARED AND LEFT TO COME BACK, rather than named again.
        #
        # The message is read when a screen OPENS, and at the front end the
        # screen that opens is the one the client puts up by itself the moment
        # nothing is on screen. Naming it on the next line is naming what is
        # already there - the client answers "that is up" and nothing opens, so
        # the message was read by the automatic opening one frame earlier and
        # the probe found an empty element. Which is the real flow anyway: a
        # dropped map clears the screen and the client brings the front one
        # back, with the reason on it.
        # BY LEAVING ANOTHER SCREEN, which is the only way to make the front
        # one open now.
        #
        # The message is read when a document opens. At the front end the front
        # document is always up, and clearing the name does not open it again -
        # the client asks for the same name one frame later, inside the close,
        # and the document that was going is revived rather than rebuilt. So
        # the lane stands on a different screen first: leaving THAT one is a
        # request for a name the closing document does not have, which is a
        # real opening, which is what a dropped map does.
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
        #
        # This click closes main.rml and opens the settings screen, and the fade
        # is still turned up to 1600 milliseconds at this point on purpose: the
        # close of main.rml is the ONLY fade-out this lane can measure, because
        # every later one happens after the setting goes back to nothing. Out
        # and in is 3200 milliseconds of screen before the settings rows are
        # there to be asked about.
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
        #
        # The click that opened this screen left the pointer where the previous
        # screen's row was, and on this screen that lands on some row and hovers
        # it. Then the click below moves the hover as well as the value, two
        # rows change, and a check that says "one row changed" fails for a
        # reason that has nothing to do with the screen being wrong.
        #
        # It surfaced when the main menu gained a row: goto_settings moved down
        # by eighteen units, the pointer landed on the row below the one it used
        # to, and a lane that had been green for a week reported that clicking a
        # setting changed 17356 pixels outside its row. The lane was right both
        # times; what it was measuring included the mouse.
        #
        # The title is not a row and activating it does nothing, which is what
        # makes it the right place to leave the pointer.
        # WHO HAS THE POINTER, asked at three moments whose answers differ.
        #
        # A mouse that has stopped working is a symptom with nothing in it: the
        # game looks the same whether the motion is going to a document nobody
        # can see or nowhere at all. So the engine is asked, before a screen is
        # up and after one has been closed, and the two answers have to differ.
        #
        # This is the check for the report that the pointer dies after opening
        # and closing the new menu - the shape of that defect is an owner that
        # does not hand it back.
        echo "mouseowner"
        echo "wait 5"

        # AND A ROW CLICKED THE WAY A PERSON CLICKS IT, which is the other half
        # of BEN-49 and the half that matters most.
        #
        # The same row the mouse check below uses, in the other direction: 1 to
        # 0 here, 0 to 1 there. The direction is what tells the two apart in the
        # log - the settings screen prints "inspector: <cvar> <old> -> <new>"
        # whichever route woke it, so a line that says 1 -> 0 in this run can
        # only have come from the click that went through SDL.
        #
        # Homed first and handed back after, for the reason written beside
        # inspector_point centre.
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
        #
        # Down twice from a screen nobody has touched with the keyboard lands
        # on the SECOND row: the first press starts the selection at the top,
        # the second steps once. So the setting Enter moves is a different one
        # from the setting the mouse clicked, which is what says the row moved -
        # a screen where Enter re-fired whatever the pointer had left focused
        # would pass a check that only asked whether some setting changed.
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key down"
        echo "wait 10"
        echo "inspector_key enter"
        echo "wait 30"
        echo "screenshot_tga df3_set_c"
        echo "wait 20"

        # DOWN PAST THE BOTTOM OF THE BOX.
        #
        # The list is taller than the space it is in, so walking down it has to
        # scroll - and scrolling is the first thing this interface has ever
        # drawn that CLIPS.
        #
        # Eight presses from row one, which lands on patch detail. Counted
        # rather than rounded up, because the walk WRAPS: twelve presses was
        # tried first and came back to the top row, which moves the highlight
        # and scrolls the list back to where it started - a frame that looks
        # almost like the one before it, for a reason that has nothing to do
        # with clipping.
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

        # The two arrows, so the check below can find them. At the first value
        # the left one is drawn dead and the right one is not, and that
        # difference is the VISIBLE half of clamping - without it a stepper that
        # has stopped looks like a control that has broken.
        # SIX NAMED VALUES STILL GET A STEPPER, which is the rule that moved.
        #
        # The cut used to be "more than five is a list"; it is now about whether
        # the values have names, because a stepper shows one at a time and a
        # name says what it is while a bare number does not. The sabre colour is
        # the first setting with six of anything, and asking for its right-hand
        # arrow is how a document says which control it got: a list has no
        # arrows to report.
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
        #
        # Each step prints where the setting came from and where it went, so
        # four steps up from nought have to read 0->1, 1->2, 2->3, 3->4: every
        # "from" is the previous "to". That is a different claim from "the
        # setting changed", and it is the one that catches a defect a single
        # step cannot show.
        #
        # It found one. The line printed the value from a pointer that
        # Cvar_VariableString returns straight into the cvar's own string, and
        # Cvar_Set frees that string before the print - so the "from" was read
        # out of freed memory. Reported from the outside as "pressing the same
        # option several times prints random descriptions", which is what a
        # busier heap looks like from a use-after-free. Nothing here would have
        # noticed: every check asked about ONE step, and one step is right often
        # enough that a freed block usually still holds the old text.
        echo "inspector_click less_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 10"
        echo "inspector_click more_r_shadowMapPCF"
        echo "wait 20"


        # THE SIX SETTINGS THAT STOPPED NEEDING A VID_RESTART.
        #
        # Each of them was made to apply while the game runs, and then sat for a
        # day where only a console could reach it - which is half a feature. The
        # rows below are the other half, and these are the questions worth
        # asking about them.
        #
        # FIRST, THAT EVERY ONE OF THEM REACHED THE DOCUMENT. The rect is asked
        # of the document rather than read off a photograph on purpose: four of
        # the six are below the fold of a list that scrolls, so a screenshot
        # cannot see them and a check that wanted to would be a check about
        # where the list happens to be scrolled to.
        echo "inspector_rect opt_r_ambientOcclusion"
        echo "inspector_rect opt_r_shadowMapSize"
        echo "inspector_rect opt_r_renderScale"
        echo "inspector_rect opt_r_ext_supersample"
        echo "inspector_rect opt_r_textureMode"
        echo "inspector_rect opt_r_ext_max_anisotropy"

        # AND SECOND, THAT PRESSING ONE DOES SOMETHING - on the two that are
        # visible without scrolling, because these go through the pointer.
        #
        # Both are put back where they were found, and that is not tidiness: the
        # frames photographed after this screen closes are compared against
        # frames taken before it opened, and a lane that left the occlusion term
        # switched off would be comparing two different pictures of the world
        # and calling the difference a menu defect.
        #
        # Occlusion first, which is a switch, so it is clicked twice: off and
        # back on. A row that fired once and then ignored the second press would
        # pass a check that asked only whether something changed.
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
        #
        # Left and right on the focused row are the rule that matters more than
        # any of the shapes: a key that means one thing on one row and something
        # else on the next is what makes an interface untrustworthy.
        #
        # The row is reached by CLICKING it, which is also a check in itself -
        # the pointer and the keyboard share one focus, so a click has to move
        # the keyboard. It leaves the value at 2, and left then walks it back
        # down to 1 and to 0 and stops there.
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
        #
        # The menu is rows in a file; nothing in the client knows they exist.
        # Two presses walk to the second row and Enter activates it, which is
        # the same path a click takes - so this says the rows come from the
        # DOCUMENT and that the keyboard and the pointer agree.
        #
        # NAMED ROWS, not "the last one". This used to press up, which wraps to
        # the bottom row, on the reasoning that the way out is always last. That
        # was true of a test screen with a Close row on it and stopped being true
        # the moment the main menu became a real one: the bottom row is Quit now,
        # and the lane pressed it and the engine did exactly as it was told,
        # thirteen seconds into a seventy-second run.
        #
        # Down twice lands on Load game whatever is above it, and where it lands
        # is checked rather than assumed - the line the engine prints names the
        # document that opened.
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
        #
        # <model> is the one thing RmlUi cannot draw: the box is laid out by
        # the document like any other, and what fills it is a refdef the client
        # submits itself, between the interface's own draws. Last in the
        # sequence on purpose - it is the only step here that leaves the
        # renderer in 3D space for a frame, and nothing above it should have to
        # know that.
        #
        # The rectangle is asked for as well as photographed, because the check
        # is that the model is inside the ELEMENT, and an element that had no
        # box at all would otherwise be indistinguishable from one drawn in the
        # right place.
        # THE CURVE OFF BEFORE THE MODEL, and this is not tidiness.
        #
        # The keyboard walk above turns the tone curve on, and the model screen
        # is checked by an EXACT colour - the hilt is drawn in a cyan nothing
        # else in the frame is. A curve applied to the frame moves that colour,
        # and the check then reports that the model did not draw at all.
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
        #
        # The screens that are left - the character, the sabre - are all Ghoul2:
        # a skeleton, a mesh bound to it, and a skin file naming a material per
        # surface. Nothing about that reaches the frame through the layout, so
        # the document can be right and the picture empty.
        #
        # THREE ELEMENTS AND THREE COLOURS, because a yes/no picture cannot tell
        # the ways this fails apart. The model bakes blue into its own surface,
        # its default skin paints green and its alternate skin red: blue means
        # the model drew and no skin was applied, green means the named skin
        # was, red where green belongs means a skin was applied and it was the
        # wrong one, and nothing at all means the skeleton never reached the
        # scene. One screenshot answers all four.
        # THE CHARACTER SCREEN, which is four lists read from the disk and a
        # man wearing what they say.
        #
        # The last two lines are the whole point of the screen: clicking the
        # second head has to change the cvar AND the man. Either alone passes on
        # a screen that is only half wired - a list that writes a setting
        # nothing draws from, or a preview that redraws from a setting the list
        # never wrote.
        # ACADEMY ONLY, and the reason is not that the document would fail to
        # open in Outcast - it would. It is that Outcast has no character to
        # choose: no models, no skins, no hilt. Its half of this is the
        # appearance screen further down, which offers the one thing that game
        # does let a person change.
        #
        # It also has to be gated because it CHANGES THINGS. This screen writes
        # the blade colour, and the Outcast run sets that colour on the command
        # line and then checks what the player spawns holding - so running the
        # screen first made the spawn read the screen's colour instead. The
        # lane failed on the check for the command line, which is a true report
        # of a coupling nobody put there on purpose.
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
        #
        # Here rather than in the tier lane because it needs NO GAME: the table
        # is in src/client/cl_moves.cpp and the preview is the same Ghoul2
        # element the character screen above has already proved draws. What is
        # new is the animation, and that is the whole reason for the walk.
        #
        # THREE OUTCOMES OF ONE NAME, and this fixture's animation.cfg was given
        # exactly the two entries that make them separable:
        #
        #   move 0  BOTH_FORCEJUMP1  in the file, loop -1  - plays and freezes
        #   move 1  BOTH_FLIP_F      NOT in the file       - said, not failed
        #   move 2  BOTH_ROLL_F      in the file, loop 0   - plays and repeats
        #
        # A screen that resolved nothing would pass a check for the miss. A
        # screen that reported nothing would pass a check for the hit. Walking
        # all three with the same click is what makes either worth printing.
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
    } > "$RUN/base/df3_rmlsettings.cfg"

    # THREE DIRECTORIES THAT LOOK LIKE CHARACTERS, and only one of them is.
    #
    # The character screen's list is not written down anywhere - it is whatever
    # is on the disk that passes three tests: a PlayerChoice.txt, a .skin file
    # for each of head, torso and legs, and an ICON beside each of those skins.
    # A reader that dropped any one of the three would still produce a list, and
    # a list is what a screen shows.
    #
    # So the fixture offers one directory that passes and two that fail in
    # different ways, and the check is as much about what is ABSENT from the
    # answer as about what is in it.
    for CHAR_DIR in df3char df3noicon df3nochoice; do
        mkdir -p "$RUN/base/models/players/$CHAR_DIR"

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

            # THE HEAD IS THE ONLY PART THAT PAINTS ANYTHING, and that is the
            # fixture working around its own model rather than a rule about
            # skins. The model has ONE surface, called body; three skin files
            # that all name it would fight over it and the last read would win,
            # so which head is chosen could not be seen. Here the two heads name
            # body and paint it green and red, and the other two parts name
            # surfaces this model does not have - which is what a torso skin
            # does to a model whose torso is a separate surface, and is
            # harmless.
            case "$CHAR_SKIN" in
                head_a1) printf 'body,df3/skin_body\n' ;;
                head_b1) printf 'body,df3/skin_body_alt\n' ;;
                *)       printf '%s,df3/skin_body\n' "$CHAR_SKIN" ;;
            esac > "$RUN/base/models/players/$CHAR_DIR/$CHAR_SKIN.skin"

            # No icon for the torso in one of them. Everything else about that
            # directory is a character.
            if [ "$CHAR_DIR" = "df3noicon" ] && [ "$CHAR_SKIN" = "torso_a1" ]; then
                continue
            fi

            python3 - "$RUN/base/models/players/$CHAR_DIR/icon_$CHAR_SKIN.tga" <<'ICONEOF'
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
        python3 "$HERE/make_test_glm.py" \
            "$RUN/base/models/players/$CHAR_DIR/model.glm" \
            --upright --shader df3/glm_baked >/dev/null

        # And one of them has no PlayerChoice.txt, which is what the old reader
        # uses to decide that a directory is a character at all.
        #
        # THE FILE HAS CONTENTS NOW, and they are the shape the shipped ones
        # have - which is not the shape reading the interface's code suggested.
        # Each entry is a picture and a block of menu script that sets THREE
        # COLOUR CHANNELS. It is a colour, not a set of clothes; what that
        # colour paints is a property of each species' own material, and
        # nothing in this file says which.
        #
        # THREE ENTRIES, and only two of them are whole. The third names two
        # channels and not the third, which must be dropped: a colour with one
        # channel left at whatever the struct was cleared to is a colour nobody
        # chose, and since most species start on plain white, "black" is not a
        # harmless default.
        #
        # The block also carries a line that is not a setcvar at all and one
        # setcvar for something else, because a reader that assumed every token
        # in the block was one of its three would take the wrong values.
        if [ "$CHAR_DIR" != "df3nochoice" ]; then
            cat > "$RUN/base/models/players/$CHAR_DIR/PlayerChoice.txt" <<'CHOICEEOF'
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
    #
    # These files are the only thing that says what a lightsabre IS - which
    # model it uses, how many blades come out of it, how long and how thick
    # they are - and a reader that got any of it wrong would still produce a
    # hilt. So the fixture writes three:
    #
    #   df3_plain   nothing but a model. Every number it does not state has a
    #               default, and the defaults are the claim: 40 long, 3 thick,
    #               one blade, drawn.
    #   df3_staff   two blades of DIFFERENT lengths, stated the way the format
    #               states them - saberLength for both and saberLength2 for the
    #               second. A reader that takes the general value and stops
    #               gives 30 twice; one that takes only the numbered value
    #               gives nothing for the first.
    #   df3_hidden  a hilt whose blade is turned off. noBlade is a separate
    #               thing from a blade of zero length, and a screen that
    #               confused them would light a sword that should be dark.
    #
    # And a fourth name in the same file as the third, because the format joins
    # every .sab into one text: a reader that stopped at the first hilt in a
    # file would find three and the count would still look plausible.
    mkdir -p "$RUN/base/ext_data/sabers"

    cat > "$RUN/base/ext_data/sabers/df3_a.sab" <<'SABEOF'
df3_plain
{
	name			"@DF3_PLAIN"
	saberModel		"models/df3hilt/hilt.glm"
}

df3_staff
{
	name			"@DF3_STAFF"
	saberModel		"models/df3hilt/hilt.glm"
	saberType		SABER_STAFF
	numBlades		2
	saberLength		30
	saberLength2	50
	saberRadius		4
}
SABEOF

    cat > "$RUN/base/ext_data/sabers/df3_b.sab" <<'SABEOF'
df3_hidden
{
	name			"@DF3_HIDDEN"
	saberModel		"models/df3hilt/hilt.glm"
	noBlade			1
}

// AND THE NAME THE SHIPPED SCREEN ASKS FOR.
//
// The appearance screen names "single_1" because that is the hilt Outcast
// gives the player, and the fixture stands in for the retail data here: a
// document that named a bench hilt would be a screen that only works on this
// machine, and one that named a retail hilt with nothing behind it would draw
// no blade and check nothing.
single_1
{
	name			"@DF3_SINGLE"
	saberModel		"models/df3hilt/hilt.glm"
}
SABEOF

    # A HILT TO HANG THEM ON, and it is upright for the same reason the
    # character is: a document looks at a model from the side.
    #
    # It carries a "*flash" tag and NOT a "*blade1" one, which is the Outcast
    # case rather than a shortcoming of the fixture: every hilt that game ships
    # predates the *blade convention and the reader has to fall back to the
    # muzzle tag, saying so once. A hilt with no emitter at all is a third case
    # and it is not this one - there the blade cannot be placed and is not
    # drawn.
    mkdir -p "$RUN/base/models/df3hilt"
    python3 "$HERE/make_test_glm.py" "$RUN/base/models/df3hilt/hilt.glm" \
        --upright --shader df3/glm_baked --tag "*flash" >/dev/null

    # A MODEL THAT STANDS UP, made here rather than committed.
    #
    # The fixture's committed model.glm is a quad in its own XY plane looking up
    # its +Z - a pancake on the floor. Every lane that photographs it does so
    # from a camera a few units above or below, where it comes out as a sliver,
    # and none of them noticed. A document looks at a model from the SIDE, and
    # from the side that quad is exactly edge-on: it drew nothing at all, and
    # the first version of this check read that as a missing skin.
    #
    # So this one is upright and faces its own -X, which is where a character's
    # front is. Generated rather than committed because changing the shared
    # model would move every colour every other lane expects from it.
    mkdir -p "$RUN/base/models/players/df3up"
    python3 "$HERE/make_test_glm.py" "$RUN/base/models/players/df3up/model.glm" \
        --upright --shader df3/glm_baked >/dev/null
    printf 'body,df3/skin_body\n' \
        > "$RUN/base/models/players/df3up/model_default.skin"
    printf 'body,df3/skin_body_alt\n' \
        > "$RUN/base/models/players/df3up/model_alt.skin"

    # The document the block above asks for. It lives here rather than in
    # assets/rml because it names a model only the fixture has: a shipped
    # document pointing at a bench model would be a broken screen in a real
    # install and a check that passed because nobody looked.
    #
    # The style is inline for the same reason it is inline in model.rml: <model>
    # is our own tag, RmlUi has no default display for it, and an element that
    # is not positioned has no box to render into.
    cat > "$RUN/base/rml/df3_g2.rml" <<'RMLEOF'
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
    cat > "$RUN/base/rml/df3_saber.rml" <<'RMLEOF'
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
    #
    # A goto_ row names a document, and a document a game does not have is a row
    # that does nothing at all when it is clicked - the setting is written, no
    # file loads, and the menu sits there. That is the least explicable way for
    # a menu to be wrong, so the client removes such rows when the screen opens.
    #
    # Checked on a document of the bench's own rather than on a shipped one.
    # The rule used to be watched through the appearance row, which existed in
    # one game and not the other - and the moment both games got the screen the
    # check became a check of nothing. A fixture that is one live door and one
    # dead one cannot stop being that.
    cat > "$RUN/base/rml/df3_doors.rml" <<'RMLEOF'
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
    #
    # This is the first list on any of these screens whose contents the engine
    # does not know until it looks: a row per file in the saves directory. So
    # the lane makes one - the same way the save lane does, "give health" first
    # because SV_SaveGame_f refuses to save a dead player - and then asks the
    # screen whether the row is there.
    #
    # Asked with inspector_rect rather than photographed: a row that exists
    # prints its rectangle, a row that does not prints "no element", and no
    # frame comparison is needed to tell those apart.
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
        #
        # The list of files means something different here - a row writes over
        # that slot instead of reading it - and the difference is one attribute
        # in the document. "New save" is the row that has to work without
        # anywhere to type: it takes the first FREE numbered slot.
        #
        # Twice, because once says nothing about the word "free": a row that
        # always saved to slot one would pass a single click and lose the
        # player's game on the second. Measured - that mutation passed until
        # this second click was added.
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
        #
        # This is the whole of what that game lets a person change mid-game:
        # there is no choice of model, no skins and no hilt - Kyle is who you
        # are - so a blade colour is all of it, and the preview is what makes
        # choosing one mean anything.
        #
        # Reached by CLICKING THE ROW rather than by naming the document,
        # because the row is half the claim: the pause screen is one file for
        # both games and this row only exists in the game that has the screen.
        # THE PAUSE SCREEN'S APPEARANCE, in Academy: the half a new game did
        # not fix.
        #
        # Two claims, and the second is the one that needed engine work. The
        # first is that the screen offers clothes, colour and blade and NOT the
        # things a new game settled - no model column, no head, no hilt. The
        # second is that changing clothes changes the PLAYER, not a setting: the
        # appearance is read at spawn, so without the frame loop watching for it
        # a person who changes in the pause menu sees nothing until the next
        # level.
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
            #
            # Orange, number one, and the number is chosen by elimination
            # rather than taste: this lane has set purple once and green once
            # by the time it gets here, and clicking either of those would be a
            # click that changes nothing - which looks exactly like a click
            # that does nothing. Measured: the first version clicked green,
            # the cvar was already green, and both halves of the check failed
            # on a screen that was working.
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
        #
        # Every other screen in this interface is reached by a key or a row.
        # This one arrives from the GAME MODULE, through the same
        # CG_UI_SETACTIVE_MENU the old interface answered - so what is being
        # checked is the seam as much as the screen: a name the new interface
        # has a document for is answered by it, and one it does not still falls
        # through to the old one.
        #
        # OUTCAST HAS NO SUCH SCREEN. Its CG_MissionFailed draws the words
        # itself with font calls and never asks for a menu, which is the sort of
        # difference between the two games that only turns up when a check is
        # written: this one was, and the Outcast lane failed on it.
        #
        # Killed rather than hurt, because the screen waits for the death to
        # finish. A LONG WAIT, and it is measured rather than generous: the game
        # sets missionStatusDeadTime a second past the death, but the death is
        # an animation the player has to finish falling through, and from the
        # kill to the document was eleven seconds here. The first version waited
        # four and asked an empty screen what it said.
        #
        # The reason arrives in a cvar as a string-package KEY with an at-sign
        # on the front, and the screen has to look the key up - a screen that
        # printed the key would look right enough to ship.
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
        #
        # The Force screen and the equipment screen are not written yet; what is
        # written is the contract they will use, and a contract that can only be
        # exercised through a screen cannot be checked until the screen exists.
        # So the command drives it, the same way "characters" drove the list off
        # the disk before there was a list to sit in.
        #
        # FP_SPEED is number two and the fixture's player has no Force powers at
        # all, so before and after are nought and three - and the after is READ
        # BACK through the same contract rather than reported from what was
        # sent. A push whose only witness is the pusher is not a push.
        echo "loadout"
        echo "wait 10"
        echo "loadout force 2 3"
        echo "wait 10"
        echo "loadout"
        echo "wait 10"

        # AND THE GAME HAS THE POINTER AGAIN.
        #
        # This is the only moment in the whole file where it can: everywhere
        # else a screen is up, and the two places the settings lane asks are in
        # the front end, where closing the new menu hands the mouse to the OLD
        # one rather than to anything that turns a view. Here there is a map
        # running and nothing on top of it, which is what the report is about -
        # the mouse that stops working after the new menu has been opened and
        # closed is a mouse whose owner never came back to this.
        echo "mouseowner"
        echo "wait 5"
    } > "$RUN/base/df3_rmlload.cfg"

    INMAP_STEP+=( +give health +wait 20
                  +save df3_save +wait 60
                  +exec df3_rmlload.cfg +wait 120 )
fi

# THE SAME SAVE LOADED THREE TIMES, AND THE ZONE ASKED AFTER EACH - SAV-14.
#
# JACoders/OpenJK#556, eleven comments, open since 2014: "There's a memory leak
# in the save/load game code which causes subsequent loads to produce allocation
# failure." Nobody there measured it, and neither had we.
#
# LeakSanitizer is the wrong tool and the sanitizers stage already says why: the
# engine frees its zone in one go at exit and reports what it freed, which is a
# different accounting, and the noise would bury the errors worth reading. The
# right tool is the engine's own, and it has been there all along - zone_stats
# prints "The zone is using N bytes ... in M memory blocks" out of Z_Stats_f.
# A leak in the load path is a number that goes up once per load and never comes
# down, which three loads of ONE save file will show and one load cannot.
#
# THE STEPS GO ON THE COMMAND LINE AND NOT IN A CONFIG. That is not a style
# choice: the save-and-load lane above has a long note about a first draft where
# the load silently never happened because it was in a config, and the lane read
# the same numbers whether or not the serialiser had written anything. Anything
# that has to actually load goes here, beside the ones already proved to work.
# THE SELECTION OVERLAY, opened on purpose so that a frame has one in it.
#
# UI-89 moved the three overlays to RmlUi, and before it they were drawn by NO
# PATH AT ALL: the cgame drew them and asked the retail HUD.MENU layout where to
# put them, and that layout has never been in this tree - assets do not live
# here - so the ask returned false and CG_DrawWeaponSelect returned early.
# Nothing in this bench had ever looked at that corner of the screen, so the
# overlay could go on being absent for ever. UI-90 then took the reader out
# entirely; the documents carry their own geometry.
#
# WHY IT GOES IN A CFG. The lane has a ceiling of ninety-six +commands and sits
# at eighty-five; a cfg is one +command whatever is in it, which is the same
# reason df3_script.cfg exists.
#
# "give all" FIRST, because a picker with one weapon in it cannot be scrolled
# and the fixture map hands out nothing. Then weapnext moves the cursor, which
# is what the cgame reports and what puts the overlay up.
#
# AND fixedtime, WHICH IS THE WHOLE REASON THIS IS RELIABLE.
#
# The overlay lives HUD_SELECT_TIME - 1400 ms of GAME time - and the first
# version of this block waited twenty units for the shot on the arithmetic that
# a unit is 12.5 ms, which would have been a margin of five to one. That
# arithmetic is only true UNDER fixedtime, which this block did not set. Without
# it a wait unit is one real frame, so how much game time twenty of them spend
# depends on how fast the machine is drawing, and the overlay can be down before
# the shutter opens.
#
# MEASURED, and it is why this note exists: the same commit, the same lane, run
# twice - 1056 pixels of highlight the first time and zero the second. A single
# green run of a timing-dependent check is not evidence, it is a coin that came
# up heads.
#
# With fixedtime 25 every frame is worth exactly 25 ms of game time and a wait
# unit is exactly 12.5 of them, so four units is 50 ms against a window of 1400.
# The clock is put back afterwards because everything later in the run compares
# frames that were measured without it.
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
    } > "$RUN/base/df3_select.cfg"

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

# Ending a cutscene by holding a key rather than by tapping one.
#
# THE CUTSCENE IS REAL, not simulated. cam_enable is a cgame console command
# that puts the client in camera mode - the same in_camera the game reads to
# decide that the player is watching rather than playing - so the code under
# test is the shipped path and not a stand-in for it. +moveup and -moveup are
# the ordinary bind commands behind the space bar, so what reaches the server is
# a usercmd with upmove held for as long as the config holds it, which is
# exactly what a finger on space does.
#
# BOTH HALVES, and the short one is the half that matters. A tap that does
# nothing is the whole point of the change: with the old code the first press
# skipped the scene outright, so the short-press check fails on the behaviour
# this replaces. The long-hold check alone would pass on a version that had
# simply kept the old tap.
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
        #
        # The layer is a tcMod scroll: it repeats. Two frames a fixed number of
        # frames apart are a fixed number of frames apart only when the machine
        # is keeping up - under a full lane sweep each frame takes longer, the
        # real interval stretches, and it can stretch onto a whole multiple of
        # the scroll period, at which point the two pictures coincide and the
        # lane reports that the sky has stopped.
        #
        # Measured: green on its own, failed once in a sweep of seventy, passed
        # again on a re-run of the same binary. A check that reports how busy the
        # machine is rather than whether anything is broken - the third one this
        # week, and the rule is written down in Bench-Blind-Spots.
        #
        # The gaps compared are 60 frames and 97, and the third shot exists to
        # make the second of those. 37 by itself was tried and is very nearly a
        # whole period: measured, 96 changed pixels against 4565 over 60 frames
        # and 37649 over 97. That is the aliasing this is about, caught in the
        # act while fixing it.
        echo "wait 37"
        echo "screenshot_tga df3_shipsky_c"
        echo "wait 20"
        echo "imagelist"
        echo "wait 20"
    } > "$RUN/base/df3_shipsky.cfg"

    INMAP_STEP+=( +wait 20 +map df3_shipsky +exec df3_shipsky.cfg +wait 260
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE BACKDROP, PHOTOGRAPHED TWICE FROM ONE PLACE - SKY-07.
#
# Two claims, and the second is the whole reason the key exists.
#
#   what it draws   the wall carries a colour that exists nowhere in this
#                   fixture except in the six sky faces, so it could only have
#                   come out of the cube;
#
#   what it does not do   NOTHING MOVES. The material this replaces is one
#                   picture laid down at two scales creeping at two speeds, and
#                   the two shots below are the exact inverse of the shipped-sky
#                   check twenty lines up: that one fails if the layer stands
#                   still, this one fails if anything drifts.
#
# The gap is 97 frames for the same reason the sky check uses two gaps - a
# scroll is periodic and a single interval can land on its period - except that
# here the expectation is stillness, so one long gap is enough and a period
# cannot hide anything.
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
    } > "$RUN/base/df3_backdrop.cfg"

    INMAP_STEP+=( +wait 20 +map df3_backdrop +exec df3_backdrop.cfg +wait 300
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE SUN REACHING A MODEL - PBR-37, and the first light in this fixture that
# comes from the map rather than from a cvar.
#
# Its own map, because the sun is parsed off a sky material and the shared room
# has no sky with a q3map_sun line in it. The room's own light is switched off
# for these frames, the same way the minimum-light lane does it, so what is left
# on the model is the sun and nothing else: r_sunLight 0 against 1 is then the
# whole of the measurement rather than a small part of a large number.
#
# TWO VIEWS AND NOT ONE, and that is the half that makes it a check about a SUN.
# A term that lifts every pixel equally is an ambient, not a light; a sun has a
# direction, so the same model seen from the east and from the west has to
# differ. The sun here comes from due east at forty degrees up, which is why the
# camera takes both.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    {
        echo "set r_fastsky 1"
        echo "r_dynamiclight 0"
        echo "r_ambientScale 0"
        echo "r_directedScale 0"
        echo "r_entityMinLight 0"
        # THE MODEL IS SPAWNED AFTER THE CAMERA MOVES, and that cost a run.
        #
        # testmodel puts the model where the camera is looking AT THE MOMENT IT
        # IS SPAWNED, and setviewpos afterwards moves the camera and leaves it
        # behind. The first version of this lane spawned once and then turned
        # twice, so both pairs of frames were of an empty room - and an empty
        # room is exactly as bright with the sun on as with it off, so the check
        # reported 0.00 and looked like a renderer that ignored the cvar.
        #
        # Yaw outside, the setting inside: the pair being compared is then two
        # frames with the model in the same place, which is what a mean over a
        # box is entitled to assume.

        # AND A WAIT BEFORE THE FIRST FORWARDED COMMAND, which is not padding.
        #
        # MEASURED, in a run directory kept with DF3_SMOKE_KEEP_RUN=1:
        #
        #     ------- Game Initialization -------
        #     gamename: DF3: 979c2a5
        #     -----------------------------------
        #     execing df3_sun.cfg
        #     Unknown command "setviewpos"
        #     ----- R_Init -----
        #
        # The exec lands BETWEEN the game module coming up and the renderer
        # starting. There is no cgame yet, no renderer, and no first snapshot -
        # so this is not a race with registration, it is a command issued
        # before the client exists at all. What puts it there is +exec sharing
        # one command-line element with +map: the console buffer runs straight
        # through to the first wait.
        #
        # ONE occurrence in the whole run, and the run was GREEN, because
        # setviewpos subtracts 25 for eye height - so the requested 0 0 -15 is
        # exactly the spawn point and the first yaw is the spawn yaw. Nothing
        # moved, and nothing in the frame said so.
        #
        # The mechanism named in the lost series was different and wrong -
        # "cgame has not registered its forwarded commands yet". The string is
        # printed in exactly one place in the tree, cl_main.cpp, inside
        # CL_ForwardCommandToServer, and registration does not enter into it:
        # both a registered cgame name and an unregistered one arrive at the
        # same `cls.state != CA_ACTIVE`.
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
        # frames above. The model is lit on the CPU, once, in
        # R_SetupEntityLighting; a world surface is lit per pixel in the
        # material shader, from a different uniform, through a different cvar.
        # Two mechanisms with one name between them is exactly the shape that
        # gets half-implemented and reported as done.
        #
        # testmodel is gone by this point, so what can move in these two frames
        # is the floor and the walls and nothing else.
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
        #
        # A pair can only say the frame changed when the cvar changed. Four
        # times the multiplier has to arrive as four times the light, and it
        # does - 14.18 and 56.00 against the same dark frame, measured - which
        # nothing but this term multiplies. It is checked in light units and not
        # in levels, because the tone curve is what makes 4x look like 1.9x on
        # screen; see tga_mean_delta --light.
        echo "r_sunLightWorld 4"
        echo "wait 40"
        echo "screenshot_tga df3_sunworld_4"
        echo "wait 10"

        echo "r_sunLightWorld 1"
        echo "r_shadowMap 1"

        # AND THE SUN'S SHADOW ATLAS, PHOTOGRAPHED.
        #
        # The shadow map is a depth attachment and no screenshot can see one, so
        # without r_shadowMapDebug every claim about the sun's cascades would
        # rest on a log line. It draws one BLOCK of the atlas into the corner,
        # and the sun's block is the one after the last light: with
        # r_shadowMapLights pinned to 2 below, that is slot 2, which this cvar
        # counts from one as 3.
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
        #
        # The pair "shadow on, shadow off" says the frame changed. It does not
        # say WHAT was removed, and the answer has to be "the sun and nothing
        # else": a shadow that also ate the ambient, or the lightmap, or the
        # lamp that is not in this room, would move the same pixels by a
        # different amount and pass.
        #
        # So the third frame takes the sun away instead of shading it, and the
        # claim is that inside the shadow those two frames are the SAME
        # picture. r_shadowMap is the lever rather than r_sunShadow because
        # r_sunShadow is latched - it decides how tall the atlas is - and a
        # lane needs both halves inside one run.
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
        #
        # setviewpos took four arguments - a position and a yaw - and cleared
        # the rest of the angles, so every frame this project has ever
        # photographed was level with the horizon. Everything above it was out
        # of reach: the sky, what the sky carries, and the sun the two commits
        # before this one spent their time on.
        #
        # It takes an optional fifth now. Negative is up, which is the engine's
        # convention everywhere else and not one this command gets an opinion
        # about. Forty degrees, because that is the elevation the fixture's
        # q3map_sun line names, so the pair is level-with-the-horizon against
        # pointed-at-the-sun.
        # THE SKY TURNED ON FOR THESE TWO, and the bench runs with it off.
        #
        # r_fastsky 1 is in SET_STEP for every lane: a black sky is what makes
        # the ordinary measurements about the floor rather than about a
        # backdrop. It also means "the camera can look up" cannot be shown -
        # what is above the horizon would be black either way, and a pair of
        # black frames proves nothing about where the camera pointed.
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
    } > "$RUN/base/df3_sun.cfg"

    INMAP_STEP+=( +wait 20 +map df3_sunroom +exec df3_sun.cfg +wait 320
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

if [ -n "${DF3_SMOKE_OVERRIDE:-}" ]; then
    {
        echo "wait 60"
        echo "screenshot_tga df3_override"
        echo "wait 20"
    } > "$RUN/base/df3_override.cfg"

    INMAP_STEP+=( +wait 20 +map df3_override +exec df3_override.cfg +wait 200
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

# THE CURVED SURFACE, TESSELLATED TWO WAYS.
#
# The map is loaded twice, at r_subdivisions 16 and then at 1, because
# r_subdivisions is read while the BSP is parsed and nowhere else - so the only
# way to see it do anything today is to load the map again with the setting
# changed. That is exactly the complaint this lane exists to make measurable.
#
# What is measured is a NUMBER, not a picture. The engine now prints how many
# vertices the map's patches turned into, and that is the quantity the setting
# controls; a silhouette that moves by a few pixels between two tessellations is
# indistinguishable from a camera that moved. The picture is taken as well, and
# checked for a shape being on screen at all, because a count that goes up while
# nothing is drawn would be a count of geometry nobody sees.
if [ "${DF3_SMOKE_PATCH:-0}" = "1" ]; then
    # ONE CONFIG FILE, and the same trap as the console lane: the command line
    # holds MAX_CONSOLE_LINES +commands and drops the END of it, which is where
    # +quit lives. Written as fifteen +commands this ran for six hundred seconds
    # and died at exit 124, and the line explaining it - "the last N were
    # dropped and will not run" - was one among several hundred. Twice in one
    # day; hence the note here as well as there.
    {
        echo "wait 20"
        echo "set r_subdivisions 16"
        echo "map df3_patch"
        echo "wait 90"
        echo "setviewpos 0 -160 -15 90"
        echo "wait 40"
        echo "screenshot_tga df3_patch_coarse"
        echo "wait 20"
        # NO vid_restart AND NO SECOND map. That is the claim: the setting is
        # applied to the world that is already up. Reloading the map here would
        # make the lane pass on the old behaviour, which is the one thing it
        # must not do.
        echo "set r_subdivisions 1"
        echo "wait 60"
        echo "setviewpos 0 -160 -15 90"
        echo "wait 40"
        echo "screenshot_tga df3_patch_fine"
        echo "wait 20"
        echo "set r_subdivisions 4"
        echo "wait 40"
        echo "map df3_room2"
        echo "wait 60"
    } > "$RUN/base/df3_patch.cfg"

    INMAP_STEP+=( +exec df3_patch.cfg +wait 900 )
fi

if [ "${DF3_SMOKE_PATCHSTITCH:-0}" = "1" ]; then
    {
        echo "wait 20"
        # AT THE DEFAULT SUBDIVISION, deliberately. The crack this lane is about
        # comes from the two patches disagreeing about how much to subdivide in
        # one direction, and that disagreement is a property of their SHAPES.
        # Forcing r_subdivisions to an extreme could make both of them subdivide
        # to the same density and take the crack away, which would be a lane
        # that passes because there was nothing to close.
        echo "map df3_patchstitch"
        echo "wait 90"
        echo "setviewpos 0 -160 -15 90"
        echo "wait 40"
        echo "screenshot_tga df3_patchstitch"
        echo "wait 20"
        echo "map df3_room2"
        echo "wait 60"
    } > "$RUN/base/df3_patchstitch.cfg"

    INMAP_STEP+=( +exec df3_patchstitch.cfg +wait 900 )
fi

if [ "${DF3_SMOKE_BIGFACE:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "map df3_bigface"
        echo "wait 90"
        # THE MARKER IS AN ANSWER, NOT A MESSAGE, and the first draft of this
        # lane asked for the answer without asking the question. "viewpos" is
        # registered by cgame when the client ENTERS the world and replies with
        # the map name; it is an unknown command when there is no world. That
        # is why bad_bsp.sh settled on it over the loaders' own progress lines,
        # which are printed part-way through a load that then fails.
        echo "viewpos"
        echo "wait 20"
        echo "map df3_room2"
        echo "wait 60"
    } > "$RUN/base/df3_bigface.cfg"

    INMAP_STEP+=( +exec df3_bigface.cfg +wait 900 )
fi

if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    # TWO FRAMES A KNOWN TIME APART, facing the sky wall. The fixture's sky is a
    # wall across the end of the room, so nothing has to look up - which is just
    # as well, since setviewpos takes a yaw and no pitch.
    #
    # Sixty frames between them at thirty a second is two seconds of game time,
    # and at 0.06 of the texture a second the bands move a little over an eighth
    # of their own width. Enough to measure, not so much that a band lands where
    # its neighbour was and the two frames come out identical.
    {
        echo "wait 60"
        echo "setviewpos 0 0 -15 90"
        echo "wait 90"
        echo "screenshot_tga df3_clouds_a"
        echo "wait 60"
        echo "screenshot_tga df3_clouds_b"
        echo "wait 20"
    } > "$RUN/base/df3_clouds.cfg"

    INMAP_STEP+=( +wait 20 +map df3_clouds +exec df3_clouds.cfg +wait 260
                  +wait 20 +map df3_room2 +wait $SETTLE )
fi

if [ "${DF3_SMOKE_CUTSCENE:-0}" = "1" ]; then
    {
        # THE THRESHOLD, WIDENED, AND BEFORE ANYTHING TOUCHES THE KEY.
        #
        # See the note over the five shots below for why: the hold is counted in
        # real milliseconds - it is a duration a person is holding a key for -
        # and this file counts frames. Four seconds is two hundred and forty
        # frames at the thirty a second this bench asks for and still twelve at
        # three, which is what makes both halves of this block hold on a machine
        # that does not reach thirty.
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
        #
        # The hold is counted in cls.realtime - it is a duration a person is
        # holding a key for, and it could not honestly be anything else - and
        # "wait" counts FRAMES. One shot twelve frames in was four hundred
        # milliseconds of eight hundred at the thirty frames a second this bench
        # asks for, and on a machine that does not reach thirty it was past the
        # end: the hold completed, the film ended, and the lane reported that no
        # bar had ever appeared. Which was true, and not what it was asking.
        #
        # Four seconds instead of eight hundred milliseconds is two hundred and
        # forty frames at thirty a second and still twelve at three, so shots at
        # 4, 8, 16, 24 and 32 frames land inside the hold on any machine this
        # will ever run on - and the check below wants ONE of them to show a
        # partial bar rather than a particular one to.
        #
        # The tap above stays six frames. It was two hundred milliseconds of
        # eight hundred before, and on a slow machine it was a skip.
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
        # which is one second at thirty a second and eleven at three - so a
        # hundred more finishes a four-second hold on the fast machine and the
        # slow one finished it before the last shot was taken.
        echo "wait 100"
        echo "-moveup"
        echo "wait 40"
        echo "cam_disable"
        echo "wait 20"

        # AND THE NEW SCREEN MAY NOT OPEN OVER A SCENE THE GAME IS DIRECTING.
        #
        # The camera is turned back on for this rather than the test being done
        # above, because escape during a cutscene MEANS SKIP IT: asked in the
        # middle of the block it would end the scene the hold checks are
        # measuring. Here there is nothing left to skip.
        #
        # Both halves, and the second is the one that makes the first mean
        # anything: a client where escape never opens the screen in a map passes
        # "it did not open during the camera" every time.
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
    } > "$RUN/base/df3_cutscene.cfg"

    INMAP_STEP+=( +wait 20 +exec df3_cutscene.cfg +wait 400 )
fi

if [ "${DF3_SMOKE_LIMBS:-0}" = "1" ]; then
    # Three readings of the same five characters, differing only by what is in
    # force between them. The first is the ordinary game. The second is the
    # setting that caused the complaint - realistic combat, which used to skip
    # every check that could have spared anybody. The third is the player who
    # wants the realistic picture and will live with the sequel, where only the
    # word of a script still counts.
    # A WAIT AFTER EVERY LINE, and it is not padding.
    #
    # dismemberable is a command the game module owns, so the console does not
    # recognise it and forwards it to the server, where it is executed on some
    # later frame. set is a command the console DOES recognise and executes on
    # the spot. Written back to back, all three readings were forwarded, the
    # whole config ran to its end - including the two lines that put the
    # settings back - and only then did the server get round to the readings.
    # All three printed the same answers, in the same second, under the
    # settings the config had just finished undoing.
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
    } > "$RUN/base/df3_limbs.cfg"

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
        # and "how long" was being counted in frames whose length is decided by
        # the machine.
        #
        # A centre print lives three seconds of GAME time. wait 30 is thirty
        # frames, and thirty frames is one second on a machine that reaches the
        # thirty frames a second this bench asks for and longer on one that does
        # not - so the three seconds covered three of these ten shots here and
        # two of them on the user's machine, from the same build. The lane was
        # reading the load average.
        #
        # fixedtime 25 hands every frame twenty-five milliseconds of game time
        # whatever it cost to draw, so wait 30 is 750 ms on any machine and the
        # ten shots span seven and a half seconds. The script waits two seconds
        # before it speaks and the print lasts three, so shots two through five
        # have it and the rest do not - four of ten, against a check that wants
        # three, with the tail clean enough to say it ENDED.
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
        #
        # The in-map ask beside INMAP_STEP happens on df3_room, which runs no
        # script at all, so "ICARUS absent" is the correct answer there and no
        # verdict may rest on it. Here the interpreter has just run ten seconds
        # of statements, so absent means something.
        #
        # ANCHORED ON ITS OWN MARKER rather than on being first or last. There
        # are other zone asks in other lanes and their number and order is not
        # this block's business - the save-leak lane already had to move from
        # head -4 to tail -4 once when the in-map ask appeared in front of it.
        # A marker cannot be shifted by somebody adding a fifth ask.
        #
        # Costs nothing against the +command ceiling: a cfg is one +command
        # whatever is in it, which is the whole reason this file exists.
        echo "echo DF3_ZONE_AFTER_SCRIPT"
        echo "zone_details"
        echo "wait 10"
    } > "$RUN/base/df3_script.cfg"


    # LAST, like the shield lane and for the same reason: this loads a second
    # map and leaves text on the screen, and every check downstream of an
    # in-map step compares frames against each other. Put first, it moved the
    # crosshair check - which has nothing to do with scripts and said so.
    # And the SECOND room again afterwards, because the run's last word is
    # +imagelist and that list is a statement about that room: the texture the
    # picmip lane measures - textures/df3/wide, 4096 by 64 - is its floor.
    # Left on the script map the check fails, and it fails talking about a map
    # that never had that texture in it. Which room it is matters: the first
    # one does not have it either, and putting that back failed identically.
    #
    # AND ALL OF IT THROUGH ONE +exec, which is not tidiness either.
    #
    # These ten steps written as +commands took the busiest lane to ninety-nine
    # against a ceiling of ninety-six, so the last four went - +path, +imagelist,
    # +wait 20 and +quit. A run that cannot reach its own +quit does not stop:
    # it drew frames for another thirty-seven minutes, until the timeout killed
    # it, and the report said the engine exited with 124. Three runs of this
    # lane, at ceilings of 900, 1200 and 3600 seconds, were spent reading that
    # consequence as a cause. Measured on the running engine through
    # /proc/PID/cmdline: ninety-nine +commands before, eighty-five after.
    #
    # The guard beside the launch now refuses a run that would do this, but the
    # guard is the second line of defence. This is the first: a cfg is one
    # +command whatever is in it.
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
        #
        # This is written once, here, because four fixtures below depend on it
        # and all four were reasoning from the wrong number.
        #
        # fixedtime 25 does hand every frame twenty-five milliseconds of game
        # time whatever it cost to draw - that part was right. But "wait N" does
        # not last N frames. The counter is decremented in Cbuf_Execute, and
        # Com_Frame calls Cbuf_Execute TWICE: once at the top and once in the
        # client section. So a wait burns two units per frame and lasts N/2 of
        # them - N * 12.5 ms, not N * 25.
        #
        # MEASURED, not deduced. A probe inside G_Roff printed level.time on
        # every applied frame of the play fixture's motion file: it starts at
        # 4200 and ends at 6100, one frame every hundred milliseconds exactly.
        # The picture taken 240 wait-units after the first one caught the prop
        # between frames eight and nine - level.time about 5050. The first shot
        # is 40 wait-units in, at about 2050, and 240 units at 12.5 ms is 3000.
        # 2050 + 3000 = 5050. The halved clock lands on the measured value and
        # the unhalved one is two thousand milliseconds out.
        #
        # Nothing below is tuned to hide this. The waits that needed to be
        # longer are longer, and the comments that stated a figure now state the
        # figure that is delivered.
        #
        # camera( ENABLE ), photographed either side of the moment it fires.
        # Forty wait-units is 500 ms and two hundred is 2500, so the script's
        # three-second wait falls between the two shots - which is what the
        # before picture, empty of the camera's change, has been saying all
        # along.
        echo "map df3_camera"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_cam_before"
        echo "wait 200"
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
        # use( "df3_target" ), photographed the same way and on the same clock.
        echo "map df3_use"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_use_before"
        echo "wait 200"
        echo "screenshot_tga df3_use_after"
        echo "fixedtime 0"
        echo "wait 20"
        # remove( "df3_gone" ), on the same fixed clock as use() and for the same
        # reason: the two shots have to fall either side of the script's
        # three-second wait whatever the machine is doing.
        echo "map df3_remove"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_rm_before"
        echo "wait 200"
        echo "screenshot_tga df3_rm_after"
        echo "fixedtime 0"
        echo "wait 20"
        # kill( "df3_dead" ), in its OWN map. See the note over the fixture: the
        # two shared one until a run proved that a shared number cannot name
        # which of two silent commands failed.
        echo "map df3_kill"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_kl_before"
        echo "wait 200"
        echo "screenshot_tga df3_kl_after"
        echo "fixedtime 0"
        echo "wait 20"
        # move( <0 160 32>, 1000 ), photographed the same way - and its wait is
        # raised for the same reason play()'s was.
        #
        # 200 units is 2500 ms after the first picture, against a script that
        # waits three seconds before it moves at all. So the old picture was
        # taken DURING the move, and the box below it passed on a prop that had
        # not arrived. It passed because the box is loose, not because the move
        # had finished, and that is a different sentence from the one the note
        # over the fixture claims.
        #
        # 600 units is 7500 ms: the move is over, the prop is where it was sent,
        # and the number under the box stops being a reading of the clock. The
        # box itself is rewritten on the measured resting place next round, with
        # both games measured rather than one game calculated.
        echo "map df3_move"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_mv_before"
        echo "wait 600"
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
        #
        # The motion file is twenty frames at a hard-coded hundred milliseconds,
        # started after the script's three-second wait: measured by the probe,
        # it runs from level.time 4200 to 6100. At 240 wait-units the picture
        # landed at about 5050 and caught the prop a third of the way from the
        # end - which read, through a calibration borrowed from move(), as a
        # travel that made no sense at all.
        #
        # 900 units is 5625 ms after the first picture, so the prop is at REST
        # when it is photographed. That is the only position worth asserting:
        # every other one is a reading of the clock.
        echo "map df3_play"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_pl_before"
        echo "wait 900"
        echo "screenshot_tga df3_pl_after"
        echo "fixedtime 0"
        echo "wait 20"
        # rotate( <0,45,0>, 1000 ), photographed at rest for the reason written
        # over play(): a picture taken while something is still moving measures
        # the clock rather than the command.
        echo "map df3_rotate"
        echo "fixedtime 25"
        echo "wait 40"
        echo "screenshot_tga df3_rt_before"
        echo "wait 600"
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
        #
        # THIS NOTE WAS WRONG TWICE AND THE LANE WAS RIGHT BY LUCK. It said the
        # script spends 2000 + 4000; the fixture was changed to 2000 + 1000 and
        # the note was not. And it said 300 frames is 7500 ms, when 300 wait
        # units are 150 frames and 3750 ms. Both errors pointed the same way -
        # they made the margin look four times bigger than it was - and the
        # lane passed anyway, on 3750 against 3000. Seven hundred and fifty
        # milliseconds is a thinner margin than anybody here thought they had,
        # so the wait is doubled: 600 units, 7500 ms, against the same 3000.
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
    } > "$RUN/base/df3_scriptrun.cfg"

    INMAP_STEP+=( +exec df3_scriptrun.cfg )
fi

# THE NAVIGATION LANE'S OWN STEP - AI-01.
#
# Its own lane and not a map appended to the script one, and the reason is
# written in that lane's own comments: the order of its maps is load-bearing,
# every check downstream of it compares frames against each other, and one of
# them already had to move once when something new appeared in front of it. A
# character walking for ten seconds of game time in the middle of that is
# exactly the kind of new thing that moves other people's measurements.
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

        echo "fixedtime 25"

        # wait N burns TWO units per frame - Com_Frame calls Cbuf_Execute twice
        # - so this is N/2 frames at 25 ms, or 12.5*N milliseconds of game time.
        # 800 is ten seconds.
        #
        # TEN SECONDS IS DELIBERATELY GENEROUS AND IS NOT A BOUND ON QUALITY.
        # A stormtrooper covers 380 units in something under three. The lane is
        # not asking "was he quick", it is asking "did he arrive at all", and a
        # tight budget would turn a slow arrival into the same red as no
        # arrival. Those are different findings. When there is a baseline to
        # compare against - which is the whole point of building this - the
        # budget can become a measurement; today it is a ceiling.
        echo "wait 800"
        echo "echo DF3_NAV_DEADLINE"

        # And the clock and the room back, for the reason the script lane gives
        # at the end of its own cfg: everything downstream compares frames of
        # other things, and neither a slowed clock nor somebody else's map is
        # what those were measured against.
        echo "fixedtime 0"
        echo "wait 20"
        echo "map df3_room2"
        echo "wait $SETTLE"
    } > "$RUN/base/df3_nav.cfg"

    INMAP_STEP+=( +exec df3_nav.cfg )
fi


# LAST of the in-map steps, deliberately.
#
# It moves the player, turns the camera round and restarts the renderer, and
# the checks that come after an in-map step compare frames against each other -
# so anywhere earlier this lane would be answering questions asked by other
# lanes. Put in the middle it broke the crosshair check, which had nothing to
# do with it and said so in a frame.
# The personal shield, which is what a hit on armour looks like.
#
# Reached with hurtme, a cheat added for this: the effect only exists in the
# half second after damage is absorbed, and nothing on this bench had ever hit
# the player. Third person, because the effect is drawn on the player's own
# model and the fixture's camera is inside his head.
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
        #
        # The effect lasts ARMOR_EFFECT_TIME - half a second of GAME time - and
        # at normal speed the whole thing is about five frames wide, so a
        # screenshot either catches it or does not. Slowing the clock buys
        # frames, but timescale MULTIPLIES the real length of a frame, and the
        # bench counts frames: wait 30 is thirty frames, and how much game time
        # thirty frames carry then depends on how busy the machine is. On an
        # idle machine the frames were short, the half second was wider than
        # the sixteen shots and the lane reported "the effect did not end"; with
        # a sweep running beside it the frames were long, the half second fell
        # between two shots and the lane reported "the effect is in 2 frames of
        # 16". Same build, same effect, two verdicts - the instrument was
        # reading the load average.
        #
        # fixedtime hands every frame the same number of milliseconds whatever
        # it cost to draw, so wait 12 is sixty milliseconds of game time on any
        # machine, and the sixteen shots below span 960 - twice the effect,
        # with room for the lag before it. Nothing the effect is made of
        # changes: it is the same half second, counted in the same clock.
        # Measured under a full parallel sweep and idle, the same sixteen
        # numbers came back.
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
        #
        # Where it is cannot be worked out from here: the client sees the state
        # that triggers it a frame or two of GAME time after the server sets
        # it. Three rounds of guessing wait counts produced three runs that all
        # photographed the wrong moment and all reported that nothing had been
        # drawn. So the lane spans the effect instead of aiming at it, and
        # tga_fade_sequence.py asserts the shape of what it finds. Measured,
        # the shell is up in frames 1 to 14 of the sixteen and the two ends are
        # empty, which is the margin this spacing exists to keep.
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
        #
        # r_refraction is latched, so this costs a renderer restart, and it is
        # worth it: a surface marked RF_DISTORTION is one the refraction pass
        # will draw, and with refraction off there IS no refraction pass. The
        # backend classified such surfaces as refracting anyway, skipped them
        # in the main pass, and nothing drew them - so everything marked with
        # that flag, in both games, silently disappeared at r_refraction 0.
        # Sixteen frames like the others, and only the first clause: what
        # matters here is that the shell exists at all.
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
    } > "$RUN/base/df3_shield.cfg"

    INMAP_STEP+=( +exec df3_shield.cfg +wait 2600 )
fi

if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    SET_STEP+=( +set cl_rmlTest 1 +set cl_inspector 1 )

    # A CLICK ON A SETTING, and then the setting read back.
    #
    # What this covers is everything from the context's hit test down: which
    # element was under the point, which listener fired, which cvar moved. What
    # it does NOT cover is the platform half - SDL handing deltas to
    # CL_MouseEvent - because nothing here has a mouse, and a lane that pretended
    # to cross that seam would be worse than one that names it.
    #
    # The click is aimed BY ELEMENT rather than by coordinate. Written as a
    # point it passed while hitting the wrong row - measured: x 500 y 54 landed
    # on auto exposure, four settings further down than intended - and a lane
    # that changes the wrong setting still sees a setting change. Asking the
    # document where the row is costs one command and cannot drift when a
    # setting is added above it.
    {
        echo "wait 20"
        # r_showtris AND NOT r_shadowMap, since the inspector's panel stopped
        # being the settings screen: it carries the debug list now, and the
        # wireframe switch is the one row in it that is neither a cheat cvar nor
        # a range - so it is the one a click can move without sv_cheats.
        echo "set r_showtris 0"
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
        # And through a renderer restart, because every texture handle the
        # panel holds is a shader index into a table that vid_restart rebuilds.
        # A document that survived one would draw with whatever shader ended up
        # at that index - which is a picture, and a wrong one, and nothing else
        # in this lane would notice.
        echo "vid_restart"
        echo "wait 240"
        echo "inspector_click opt_r_showtris"
        echo "wait 10"
        # AND A CHEAT ROW, which is the half r_showtris cannot see.
        #
        # Most of the debug list is CVAR_CHEAT and UI_OptionLocked draws those
        # locked while cheats are off; this bench runs with devMode 1, so
        # r_nocull has to MOVE. It did not, and nothing here noticed: the lock
        # was reading a cvar called sv_cheats, which this engine does not have,
        # so every cheat row was locked forever on a machine with cheats on.
        # Found by a question rather than by a check, which is what this line is
        # for.
        echo "set r_nocull 0"
        echo "wait 5"
        echo "inspector_click opt_r_nocull"
        echo "wait 10"
    } > "$RUN/base/df3_inspector.cfg"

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
    printf '%s\n' "$DF3_SMOKE_MAPSTEPS" | tr ';' '\n' > "$RUN/base/df3_mapsteps.cfg"
    MAP_STEP=( +exec df3_mapsteps.cfg )
fi

# On a real map, turn the script interpreter's own trace on.
#
# g_ICARUSDebug is WL_ERROR by default, which says only that something failed.
# WL_DEBUG prints every statement as it runs - "npc_roshintro1(52): sound(
# CHAN_VOICE_GLOBAL, sound/chars/rosh/01rop003.mp3 ); [24100]" - and that is the
# observable for the question a retail map is here to answer: did the scripted
# sequence actually run, and how far did it get. The fixture map has no scripts
# in it, so this costs the ordinary lanes nothing and is left off there.
#
# g_subtitles puts the spoken lines in the log as well, which is how a run with
# no sound assets still shows what was said.
if [ -n "${DF3_SMOKE_MAP:-}" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 +set g_subtitles 1 )
fi

# cg_shadows 1 is the MARK path specifically - 2 is stencil and draws no polygon
# at all, which would make this lane green by drawing nothing. It is already the
# default; it is set anyway, because a lane that depends on a default is a lane
# that breaks silently when the default moves.
#
# Down here rather than beside the shader, because SET_STEP is created empty a
# few lines above and anything added before that is thrown away.
if [ "${DF3_SMOKE_SHADOW:-0}" = "1" ]; then
    SET_STEP+=( +set cg_shadows 1 )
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
    #
    # Every check here is an equality on a colour - that is the whole design:
    # one square per tcMod, each in its own colour, so a count of a colour is a
    # count of a square. Ambient occlusion MULTIPLIES the finished frame, so
    # anything it touches stops being exactly the colour it was painted.
    #
    # Measured when the occlusion term moved to half resolution: the smallest
    # square lost thirteen per cent of its pixels, 507 to 442, and the lane
    # reported that a tcMod had stopped working. It had not - the term is
    # evaluated at half the density and stretched back out, so the contact
    # fringe along the square's own edge comes out about a pixel wider, and a
    # pixel of fringe is a pixel that is no longer 100,0,200. With the term at
    # full size the same frame gives 507 again.
    #
    # So the two are separated rather than one being tuned around the other:
    # this lane asks about texture coordinates and the occlusion lane asks about
    # occlusion. Neither is measuring the other by accident.
    SET_STEP+=( +set r_ambientOcclusion 0 )
fi

if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    # Straight up, and inside the room. A light at the eye casts no visible
    # shadow at all: what a light cannot see is exactly what the camera cannot
    # see, so every lit pixel comes back unshadowed and a shadow term that does
    # nothing looks the same as one that works. The offset is forward, left, up
    # in the camera's own axes.
    #
    # Overhead rather than oblique, and that took a picture to settle. An oblique
    # light throws the canopy's shadow a long way down the room, where it is a
    # thin band near the horizon; from overhead it lands under the canopy, which
    # the eye is BELOW and therefore sees past.
    #
    # AND A LAMP TWELVE TIMES WHITE, which is a number about this fixture and
    # not about the game.
    #
    # The floor here is "rgbGen const 0.12" - deliberately, because the pass
    # that draws one light at a time adds its light over whatever the base pass
    # drew, and a dark constant is the clearest backdrop a shadow can have. The
    # summed-lights path is a physical one: it multiplies the surface's ALBEDO,
    # and this floor's albedo is a tenth of white. So a white lamp lights it to
    # 41 against the shadow's 30, and every check below would then be measuring
    # a difference of ten levels.
    #
    # Twelve puts the lit floor back at the top of the range, which is where the
    # numbers in this lane were measured. It is not a claim about how bright a
    # lamp should be - that is PBR-23, and it is decided by looking at a retail
    # map, where a wall's albedo IS its texture and no such correction is
    # needed.
    #
    # AND THE OLD FALLOFF CURVE WITH IT, because this lane is about shadows.
    # r_dlightFalloff 1 is the inverse square and it collects a light tightly
    # around its source: at six tenths of the radius - which is where this floor
    # is - it keeps about a twentieth of what the id Tech 3 curve keeps. The
    # curve itself is measured further down, in two frames of its own.
    SET_STEP+=( +set r_headlight 1 +set r_headlightRadius 1024
                +set r_headlightColor "3 3 3"
                +set r_dlightFalloff 0
                +set r_headlightOffset "0 0 250" )
    HEADLIGHT_ON=1
fi

# A LAMP THAT DOES NOT REACH EVERYTHING, for the clustered-light lane.
#
# The radius is the whole fixture. Clustering only does anything where a light
# is in some clusters and not others: a lamp reaching a thousand units from
# inside a room this size is in every one of them, every cluster's mask is all
# ones, and "the picture did not change" is then true of a grid that works, a
# grid that is off, and a grid that puts every fragment in cluster zero. The
# lane would pass three ways and mean one.
#
# 320 units, offset forward and up, lights the near half of the floor and leaves
# the far half to the ambient. Measured on this fixture: 1406 of the 2304
# clusters hold the lamp, and the 898 that do not are the far SLICES - within
# any one slice, either every tile holds it or none does, because a sphere 256
# units across at 160 units from the eye subtends the whole of a frame that is
# only 111 units wide at that depth.
#
# That shape is what the lane can and cannot see, and the note over
# stage_smokecluster in tools/ci/local.sh has the three mutations it does not
# catch and why. It is not a fixture that could be improved into catching them:
# a mask only changes the picture where it says NO to a light that reaches, and
# the bounds are generous by construction, so the disagreement always lands
# where the falloff is already nought.
#
# The falloff and the colour are the shadow lane's, for the shadow lane's
# reasons: the old curve keeps the light spread over the floor instead of
# collecting it at the source, and this floor's albedo is a tenth of white.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    SET_STEP+=( +set r_headlight 1 +set r_headlightRadius 320
                +set r_headlightColor "3 3 3"
                +set r_dlightFalloff 0
                +set r_headlightOffset "160 0 40" )
    HEADLIGHT_ON=1
fi



# DF3_SMOKE_PLAIN draws the scene and only the scene - no sky, no interface -
# and asserts nothing about the picture. It exists for comparing one run against
# another rather than for checking either one on its own, and everything it
# removes was measured before it was removed:
#
#   the sky sits at the far plane, so a hundredth of a degree of view angle left
#   over after the camera has otherwise settled is worth several pixels. Two runs
#   of the identical binary differ by about four per cent of the frame on the sky
#   views and by nothing at all anywhere else. That was chased for an hour as if
#   it were a defect in the renderer;
#
#   the interface is drawn against real time rather than against the frame
#   counter - the console cursor blinks, and the fixture's own head-up display
#   moves - so two runs disagree on a few hundred pixels of it however carefully
#   the camera is pinned.
#
# Neither is a reason to widen the tolerance on a frame comparison. A tolerance
# wide enough to swallow a blinking cursor is wide enough to swallow a wall.
# The console frame is the text check, and its cursor blinks on real time rather
# than on the frame counter - thirty-four pixels that differ between any two runs
# and have nothing to do with anything being rendered. A plain run is for
# comparing scenes, so it does not open the console at all.
# THE CONSOLE IS A DOCUMENT NOW, and the picture alone cannot say so.
#
# A screenshot of a panel with text on it looks the same whichever code drew the
# text, so the frame check below - two hundred colours - passed for a week
# before any of this and would pass again if the document silently failed to
# load and the old console drew instead. What the picture cannot see, the
# document can be asked.
#
# inspector_rect names an element and prints where it is. Three things are worth
# asking:
#
#   the drawer is ON the screen. It slides in from the right, and the first
#   version slid halfway: it stopped at con_height rather than at all the way
#   open, so its right-hand half sat outside the frame. What that looked like
#   was a MISSING TAB - three tabs, a gap the width of a fourth, then the rest -
#   which reads as a bug in the list that builds them, and the list was right.
#   A tab whose box runs past x 640 is that defect and nothing else.
#
#   a tab click changes which settings are shown. Clicked and then asked, twice:
#   a row from the tab that was chosen has to exist and a row from the tab that
#   was not has to be gone. One without the other passes on a panel that shows
#   everything and on a panel that shows nothing.
# A CONFIG FILE AND ONE +exec, and that is not tidiness.
#
# The command line holds MAX_CONSOLE_LINES +commands and drops the rest, and
# what it drops is the END of the line - which is where +quit is. Writing these
# eleven steps as +commands pushed the busiest lane over the limit, the engine
# never got its +quit, and the lane failed six hundred seconds later with exit
# 124. The one line that said why was "the last N were dropped and will not
# run", among several hundred others. A config file is one +command whatever is
# in it.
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
    #
    # This shipped, in 0.2.1, and it was not a rendering defect: the teardown
    # that drops the document sat BELOW CL_RmlFrame's early return, and that
    # return fires in exactly the state a shut console leaves behind - so
    # rml_console stayed non-NULL forever, CL_RmlWantsMouse kept answering yes,
    # and CL_MouseEvent swallowed every motion event in the game. The mouse was
    # dead from the first time anyone pressed the tilde key until they quit.
    #
    # No frame could have caught it. The console was shut, so the pictures on
    # either side of the bug are identical. What differs is whether the document
    # is still there when nobody asked for it, and the document can be asked.
    echo "wait 40"
    echo "inspector_rect input"
    echo "wait 10"

    # AND THE CONSOLE IS DEVELOPER MODE'S, WHOLE.
    #
    # Turned off with the console already shut, so the next toggle is an OPEN
    # that has to be refused - and refused out loud, because a key that does
    # nothing and says nothing is a broken key. Then asked for the input line,
    # which must find no document at all.
    #
    # Put back on afterwards: everything else on this bench runs with cheats.
    echo "set devMode 0"
    echo "wait 10"
    echo "toggleconsole"
    echo "wait 20"
    echo "inspector_rect input"
    echo "set devMode 1"
    echo "wait 10"
} > "$RUN/base/df3_console.cfg"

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
#
# WL_DEBUG is level four and the default is one - errors only - so without this
# the script lane could see its failures and none of its successes, which is
# half the question.
#
# NOT through DF3_SMOKE_MAP, which is the other way to put a lane on its own
# map and would have been one line. That switch forces DF3_SMOKE_PLAIN, and
# PLAIN sets cg_draw2D 0 - so the lane whose whole observable is text the
# script put ON THE SCREEN would have run with the screen's text switched off.
# It did, once, and the frame came back with nothing in it, which reads exactly
# like a script that never ran.
if [ "${DF3_SMOKE_SCRIPT:-0}" = "1" ]; then
    SET_STEP+=( +set g_ICARUSDebug 4 )
fi

# AND THE SAVE LANE NEEDS IT TOO, which cost a whole run to notice.
#
# The round trip on a scripted map came back "BEFORE printed 0 time(s), AFTER 0"
# - a fourth outcome that was not among the three the fixture was written to
# tell apart, and it is not a fact about the engine at all. print() is traced at
# WL_DEBUG like every other statement, g_ICARUSDebug defaults to WL_ERROR, and
# this lane had never needed the trace because it had never had a script.
#
# Worth keeping as written rather than folded into the line above: a count of
# zero on BOTH sides means the instrument is not plugged in, and a count of zero
# on one side means something happened. They are different readings and they
# should not be reached by the same reasoning.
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
    #
    # get( FLOAT, "SET_SKILL" ) reads g_spskill->integer, and the whole point of
    # the fixture is that the number comes from OUTSIDE the script: a get() that
    # returned a constant, or that quietly returned nothing at all, would print a
    # line the assertion could not tell from a working one. Two is chosen rather
    # than the default of zero because zero is what an unregistered cvar, an
    # unfound name and an uninitialised float all read as.
    SET_STEP+=( +set g_spskill 2 )
fi


# THE FALL STANDS STILL unless its own configuration says otherwise.
#
# Everything else in this run compares two frames of the same scene - the
# crosshair pair, the model pair - and a surface that animates on the clock puts
# its own motion into every one of those differences. Measured: the crosshair
# check came back nine thousand two hundred pixels against a ceiling of four
# thousand six hundred, and the extra was the water.
#
# So the lane's default is frozen, and the fall's own configuration is the only
# thing that starts it, for exactly the two frames that measure it.
if [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    SET_STEP+=( +set r_liquidWaveSpeed 0 )
fi

# The new interface switched on and NOTHING ELSE SAID. See the note over
# df3_front.cfg: what this lane measures is what the engine puts up by itself.
#
# Here rather than beside that config, because SET_STEP is emptied further down
# and an append above that line is an append to an array that is about to be
# thrown away - which is exactly what happened, and the symptom was a lane
# reporting that no document was up while the switch it thought it had set read
# back as zero.
# The string table, asked four questions whose answers are four different states.
#
# Outcast's localisation has two halves and they are indistinguishable in a
# string: retail text being readable, and a translation overriding it, both end
# with the right words under the right key. A check that reads only the words
# passes with the .sp reader deleted - the .str entry stands alone and looks
# exactly like a successful override.
#
# So the engine says where each one came from, and the four keys are chosen so
# that every answer it can give is demanded by one of them.
# THE NEW INTERFACE, READING ITS LABELS OUT OF A FILE.
#
# Written by the lane rather than kept in the fixture, because it is a stress
# and not a default: one of these labels is deliberately far longer than the row
# it goes in, and leaving that in every run would move boxes other lanes measure.
#
# Both halves of localising a screen are here, and the second is the one nobody
# remembers until a translator complains:
#
#   the label comes from the file at all - which cannot be seen in an English
#   build, because the file and the binary say the same thing until one of them
#   is changed;
#
#   the label FITS. German runs about half again the length of English and
#   Russian further, and these rows were laid out against words somebody typed
#   in English.
# THE FRONT SCREEN IS THE NEW ONE, without anybody naming a document.
#
# Every other lane that shows an RmlUi menu sets cl_rmlMenu itself, which proves
# the document works and says nothing about whether the engine would ever reach
# it. The engine asks for screens BY NAME - UI_SetActiveMenu( "mainMenu" ) from
# three places - and until that name resolved to a document, the new interface
# was something you could only get to by typing.
#
# So this lane sets the switch and touches nothing else: no cl_rmlMenu anywhere.
# What comes up is whatever the engine decided to put up.
# THE DATAPAD, ASKED FOR BY NAME AND ANSWERED BY A DOCUMENT.
#
# The screen the client game used to draw. It is a document now, filled from one
# call that returns what the player HAS - see src/engine/api/datapad.h - and the whole
# claim of this lane is that the data crossed: a weapon the fixture handed out
# has to appear as a row, on a page nobody named in the markup.
#
# "give all" first, because an empty datapad and a broken one look identical. It
# is also the only way the fixture can have anything: there is no campaign here,
# so the player starts with a blaster and nothing else.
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
    } > "$RUN/base/df3_datapad.cfg"

    INMAP_STEP+=( +exec df3_datapad.cfg +wait 240 )
fi

if [ "${DF3_SMOKE_UILOC:-0}" = "1" ]; then
    mkdir -p "$RUN/base/strings/english"

    # The package name is the FILE name, so these become DF3_OPT_<CVAR>, which
    # is what UI_OptionLabel derives from the setting's own name.
    {
        echo 'VERSION "1"'
        echo 'CONFIG "df3 test fixture"'
        echo ''
        echo 'REFERENCE	R_SWAPINTERVAL'
        echo 'LANG_ENGLISH	"vsync from the string file"'
        echo 'ENDMARKER'
        echo ''
        echo 'REFERENCE	R_SWAPINTERVAL_1'
        echo 'LANG_ENGLISH	"on from the string file"'
        echo 'ENDMARKER'
        echo ''
        # THREE LENGTHS, ON THREE ROWS OF THE SAME KIND, in one frame.
        #
        # This used to name the answer - sixteen fits, seventeen wraps - and a
        # written-down answer is a thing to maintain: the row grew a switch, the
        # label lost a trailing space, and the number moved twice in one day
        # while the lane reported each move as a defect.
        #
        # So the lane MEASURES the margin instead of asserting it. Three labels
        # of known length, all on toggles like the untouched row they are
        # compared against, and what comes out is the longest that still fits.
        # It fails only when that number gets SMALLER, which is the thing worth
        # knowing: the screen has less room for a translator than it had.
        echo 'REFERENCE	R_SHADOWMAP'
        echo 'LANG_ENGLISH	"1234567890123456"'
        echo 'ENDMARKER'
        echo ''
        echo 'REFERENCE	R_AUTOEXPOSURE'
        echo 'LANG_ENGLISH	"1234567890123456789"'
        echo 'ENDMARKER'
        echo ''
        echo 'REFERENCE	R_SOFTPARTICLES'
        echo 'LANG_ENGLISH	"1234567890123456789012"'
        echo 'ENDMARKER'
    } > "$RUN/base/strings/english/df3_opt.str"

    {
        echo 'VERSION "1"'
        echo 'CONFIG "df3 test fixture"'
        echo ''
        echo 'REFERENCE	DISPLAY'
        echo 'LANG_ENGLISH	"display from the string file"'
        echo 'ENDMARKER'
    } > "$RUN/base/strings/english/df3_group.str"
fi

if [ "${DF3_SMOKE_STRINGS:-0}" = "1" ]; then
    {
        echo "wait 20"
        echo "string DF3_TEST_FROM_SP"
        echo "string DF3_TEST_OVERRIDDEN"
        echo "string DF3_TEST_ONLY_IN_STR"
        echo "string DF3_TEST_NOT_ANYWHERE"
        echo "wait 10"
    } > "$RUN/base/df3_strings.cfg"

    SET_STEP+=( +exec df3_strings.cfg +wait 40 )
fi


# Which lighting path this run measures, said out loud instead of inherited from
# a device limit.
#
# Every picture in this file was taken under fastlight, and not because anybody
# chose it: the PBR path needed more descriptor sets than lavapipe has, so it
# switched itself off and nothing here ever exercised it. That is fixed - the
# five material textures share one pushed set now - which means the default lane
# would silently start measuring a different renderer than the one its expected
# colours came from.
#
# So the default lane asks for fastlight, and PBR gets a lane of its own.
# DF3_SMOKE_PBR=1 turns it on; it is not in the stage list yet, for the same
# reason the vid_restart lane is not: it still has something to say.
#
# 24.09 (BND-02): there is no fastlight any more - the renderer has one
# lighting path and refuses a device that cannot carry it - so every lane here
# measures PBR, and the expected colours are PBR ones.
# The character's skin is not checked here yet, and what is missing is written
# down because it was nearly claimed twice.
#
# The defect is measured, and by the engine rather than by a frame. With the
# three-part skin name this fixture cannot satisfy, G_SetG2PlayerModel printed
#
#     "models/players/df3/|head_a1|torso_a1|lower_a1" handle 0, configstring 1
#
# - RE_RegisterSkin said it could not register that skin, and the gamecode set a
# custom skin of 1 anyway, which the renderer resolves as a skin HANDLE through
# R_GetSkinByHandle. A model wearing whatever skin 1 happens to be.
#
# What cannot be shown from a picture yet, and why:
#
#   the character has not been identified in any frame here. The white blob this
#   file checks is the FLOOR - the check a few lines up says so - and the frame
#   is byte-identical with the skin path fixed and broken, which is the proof
#   that the model is not what those pixels are;
#
#   and with the single skin this fixture has, the handle and the configstring
#   index are BOTH 1. They agree by accident, which is the whole reason this
#   defect survived - a fixture where the two numbering spaces cannot diverge
#   cannot tell them apart.
#
# So: put the character in frame and identifiable, then register a second skin
# first so the handle is not 1, and the colours below become the check. The
# green, red and white are here for that.
#
# A lane was written that asserted the model wears model_default.skin - green in
# this fixture, against the white baked into the .glm - and it failed, and the
# failure was read as the mCustomSkin defect. It was not. Asking the engine
# directly, with a print inside G_SetSkin, showed that G_SetSkin is never called
# in this fixture at all: nothing sets a skin, so nothing can set the wrong one,
# and the white on screen is the baked shader that was never overridden.
#
# So the frame proved nothing about mCustomSkin, and a lane whose message names
# a defect it cannot see is worse than no lane. What it did find is bigger and
# is now the open question: the character-model path does not run here. The
# fixture keeps its colours - green skin, red alternate, white baked - because
# they are what will make the answer visible once it does.
# The packing lane reads the ROUGHNESS DEBUG VIEW rather than the shaded
# picture, so it asks for it here rather than leaving it to whoever runs the
# lane. See the check further down for why the shaded picture is unusable.
if [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    # Three is "roughness", which is what the packing check reads. It is a
    # variable rather than a constant because the OTHER views are the diagnosis
    # of the black-world-surface defect and each of them is one run:
    #
    #   DF3_SMOKE_PHYS_VIEW=0   the shaded picture, where the squares are black
    #   DF3_SMOKE_PHYS_VIEW=1   diffuse - zero if metalness reads as one
    #   DF3_SMOKE_PHYS_VIEW=18  nl - zero if the light vector never arrives
    #
    # "debugview" with no argument prints the whole list.
    SET_STEP+=( +set r_debugView "${DF3_SMOKE_PHYS_VIEW:-3}" )
fi

# TWO SETTINGS THAT NO LONGER EXIST, AND NINETY LANES THAT THOUGHT THEY SET THEM.
#
# What stood here put +set r_normalMapping and +set r_specularMapping on every
# lane's command line - 1 for the three material lanes, 0 for all the rest - and
# neither cvar has been declared since vk_init.cpp deleted them. Read the note
# there: normal and specular maps are what a material IS, so vk.normalMappingActive
# and vk.specularMappingActive are qtrue unconditionally now.
#
# So the else branch was the whole cost of it. Eighty-odd lanes believed they
# were photographing a world with the material textures OFF, and were
# photographing one with them on, exactly like the three that ask for them. Any
# check written to tell those two states apart had nothing to tell apart, and
# would have passed by measuring one thing twice.
#
# Nothing in a frame changes by deleting this, and that is the point - the four
# arguments were already doing nothing. What changes is that the file stops
# saying otherwise, and four +arguments come off a command line that has hit
# MAX_CONSOLE_LINES four times.
#
# Found by tools/ci/check_console_vocab.py, which is the first thing in this
# tree that reads what the bench issues against what the tree registers. It was
# not found by any lane, because a cvar nobody declares takes any value quietly.

# Which character, and which skin on him.
#
# The three parts are pinned to model_default here because that is the only skin
# the generated .glm has. DF3_SMOKE_CHAR_SKIN takes either one name for all three
# or three separated by "|", and the word "retail" leaves all three unset so the
# engine's own defaults apply - head_a1, torso_a1, lower_a1, which is what a
# player actually starts with and which is the input that produced the wrong
# custom skin. Those three names build the "|head|torso|legs" form, and a model
# that has no such parts fails to register, which is the whole case.
# A RETAIL RUN IS NOT A FIXTURE RUN, and the fixture's own art has to get out of
# the way of the install's.
#
# fs_basepath is searched before fs_cdpath, which is right for everything this
# build ships and wrong for exactly one directory: models/players. The fixture
# writes its own _humanoid skeleton there - a handful of bones and a three-line
# animation.cfg, built by make_test_gla.py so that the bench has a character at
# all - and on a retail map that file SHADOWS the install's twelve hundred
# animations.
#
# What that looks like from the outside is not a missing file. It is a map that
# loads, a frame that draws, and then: "jedi_student01 does not have anim
# BOTH_STAND10", hundreds of "Event out of range in animevents.cfg", a script
# that waits for an animation that will never play, ICARUS's runaway-loop
# safety, and a core dump. An hour was spent reading the engine's animation
# parser, which was innocent - the file it parsed was ours.
#
# So the fixture's characters are removed and the player is left at the game's
# own default. This is done at the end rather than by not generating them,
# because the generation is spread over a dozen lanes and one directory removed
# here cannot be forgotten in one of them.
if [ -n "${DF3_SMOKE_CDPATH:-}" ]; then
    rm -rf "$RUN/base/models/players"

    # AND THE ITEM AND WEAPON TABLES, for the same reason and with the same
    # symptom one step further on.
    #
    # make_item_tables.py writes every weapon in the game pointing at the
    # fixture's own model - one square standing in for a blaster - because the
    # fixture has no weapon art and cgame refuses to start without a model for
    # each. With the fixture's characters gone that stand-in is gone too, and
    # cgame stops the level on the way in:
    #
    #   RE_RegisterModel: NULL name
    #   ERROR: Couldn't find weapon model models/players/df3/model.glm
    #   DROPPED
    #
    # A retail install has its own tables and its own weapons; ours are in
    # front of them only because fs_basepath is searched first. These two files
    # are the only part of the fixture that is a SUBSTITUTE for retail data
    # rather than an addition to it, so they are the only two that go.
    rm -f "$RUN/base/ext_data/items.dat" "$RUN/base/ext_data/weapons.dat"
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
#
# DF3_SMOKE_WRAP holds a command that the engine is passed to. It exists because
# a lane that reproduces a crash is only half of what a crash needs - the other
# half is the stack, and the whole point of getting a hardware crash onto this
# bench is to stop reading it out of screenshots.
#
#   DF3_SMOKE_WRAP="gdb -batch -ex run -ex bt -ex 'info registers' --args"
#
# The words are split on spaces deliberately, so the value is a command and its
# flags rather than a shell line; anything that needs quoting goes in a script.
WRAP=()
if [ -n "${DF3_SMOKE_WRAP:-}" ]; then
    read -r -a WRAP <<< "$DF3_SMOKE_WRAP"
fi

# WHAT THIS BUILD SHIPS, AND WHETHER IT ARRIVED.
#
# Last of all, because it is a picture of the run directory and everything above
# writes into it. Taken any earlier it describes a directory that does not exist
# yet.
#
# In a normal lane the manifest is generated FROM the run, so it is accurate and
# the engine's report is one quiet line. That is not decoration either: it means
# every lane exercises the manifest tool and the code that reads it, and a
# report that started naming files that are plainly there would fail sixty lanes
# at once rather than none.
#
# DF3_SMOKE_MANIFEST=1 replaces it with the BUILD's manifest, which describes
# twenty files while this run has nine of them. That is the exact shape of the
# install that went wrong: a person copied shaders.pak and the fonts, the
# interface documents and our materials and our pictures stayed behind, and
# nothing anywhere said so.
#
# DF3_SMOKE_MANIFEST=none removes it altogether, which is the same install seen
# from further back - no manifest, so nothing of ours arrived at all.
case "${DF3_SMOKE_MANIFEST:-0}" in
    1)
        [ -f "$BUILD/base/df3_manifest.txt" ] || {
            echo "no manifest in the build: $BUILD/base/df3_manifest.txt" >&2; exit 2; }
        cp "$BUILD/base/df3_manifest.txt" "$RUN/base/df3_manifest.txt"
        ;;
    none)
        rm -f "$RUN/base/df3_manifest.txt"
        ;;
    *)
        # A packed run wrote its manifest before packing (see DF3_SMOKE_PK3).
        if [ "${DF3_SMOKE_PK3:-0}" != "1" ]; then
            python3 "$HERE/../package/manifest.py" "$RUN/base"
        fi
        ;;
esac

# LP_NUM_THREADS=0 - LAVAPIPE ON ONE THREAD, AND IT IS ABOUT THE PICTURE.
#
# lavapipe rasterises across several worker threads and divides the frame
# between them. Under load that division is not always the same division, and
# what comes out is a frame assembled from tiles that were not all finished:
# right content, wrong in a band. It is rare, it looks exactly like a rendering
# defect, and it is indistinguishable from one in a report - a lane failed here
# once with "spread 6, limit 4" while two quiet runs of the same binary gave 0
# and 1, and it was filed as a flake because nothing else explained it.
#
# The other project measured it properly rather than filing it: 20 of its 22
# lanes hold their picture under concurrent load, two do not, and at
# LP_NUM_THREADS=0 all 22 do. The cost is wall-clock and not work - 6.4 seconds
# to 10.4 for the same processor time - which is exactly the trade a bench
# wants. A sweep runs its lanes in parallel anyway, so the cores are busy
# regardless; what changes is that one lane's frame is one lane's frame.
#
# Their number, taken as given, rather than reproduced here. It closes BEN-57.
#
# AND IT MOVED THE TIMEOUT, which is the part worth writing down beside it. A
# single-threaded rasteriser is about half as fast in wall-clock at the same
# processor cost, and eight of the heaviest lanes - the ones that photograph
# twenty frames, or run at 2560 wide, or load two maps - crossed a ceiling of
# 600 seconds that had been chosen when they did not. What came back was eight
# lanes reporting "the engine exited with 124", which reads like eight hangs
# and was one setting.
#
# So the ceiling is 1800 now, and the reason it moved a second time is that the
# LOAD moved, not the lanes. It is a guard against a HANG - a lane that will
# never finish, holding a shard of the sweep behind it - and a guard has to sit
# above the slowest thing that legitimately happens under the load the sweep
# actually applies.
#
# Seven lanes were pinned to 1800 when this said 1200, and the pins hid the
# general case: the sweep of 29.08 lost smokeshield at 1219 seconds,
# smokermlsettings at 1233 and smokejolimbs at 1212 - three lanes sitting on a
# ceiling that seven of their neighbours no longer had. A pinned value is
# invisible to the lane next to it, which is the second time that lesson has
# been paid for here. One number, and the pins agree with it.
#
# THE HONEST LANE TIME IS NOT WHAT THIS MACHINE SAYS IT IS, either, and that is
# worth the line: smoketurn took 623 seconds in that sweep on twenty-four cores
# and 190 seconds in the two-core sandbox running two lanes at once. A lane is
# three times slower on the fast machine because the sweep deals twenty-two of
# them onto twenty-four cores and each one is a single-threaded rasteriser with
# an X server beside it. See sweep.sh: the shard count is what to change if
# these keep firing, not this number.
# How many threads decode pictures. The engine's default is one per core, which
# is right for a player and wrong for a bench running sixteen engines at once;
# the queue (tools/ci/lane_queue.py) asks for two through this, and a lane run
# on its own keeps the default.
IMAGE_THREADS_STEP=()
if [ -n "${DF3_SMOKE_IMAGE_THREADS:-}" ]; then
    IMAGE_THREADS_STEP=( +set r_imageThreads "$DF3_SMOKE_IMAGE_THREADS" )
fi
# CHEAP DRAWING - DF3_SMOKE_CHEAP=1 (BENCH-TIME rule 4, BEN-100).
#
# The engine's defaults are a player's, and on lavapipe they are most of what a
# lane pays for: four samples a pixel, ambient occlusion, two shadow maps, soft
# particles and refraction, every frame, in lanes that ask about a save, a
# script or a menu. Measured on 24.09 with the machine at load ~177, one lane at
# a time: smokesave 131 s -> 40 s, smokescripta ~260 -> 79, smoke ~135 -> 48,
# every check still green and still there. What moved were pixel counts on the
# edges the samples used to smooth - the model difference 33306 -> 33672, the
# sky share 0.7985 -> 0.8009 - with every slack 0.30 or more.
#
# THROUGH autoexec_sp.cfg AND NOT THE COMMAND LINE, for two reasons. The
# sample count is read once, when the renderer starts, and the engine runs the
# autoexec before that; and the command line has a ceiling this bench has hit
# four times (see below), which five more +set would walk towards. The
# autoexec also runs BEFORE the command line's +set is applied, so anything a
# lane sets itself - on the line or in its own cfg later - still wins, which is
# the order DF2 chose for the same switch (BENCH-147).
#
# A LANE ABOUT WHAT THIS TURNS OFF REFUSES IT, and the list is of the variables
# that make those lanes rather than of lane names, so a new lane on the same
# variable refuses without anyone remembering to add it. It errs towards
# refusing: some of these (fog, weather, the menu light) may well be fine, and
# a pair of sweeps - cheap against full, lane_queue.py compare and covers -
# is what takes a name off. r_autoExposure is not in the set because the bench
# already pins it off for everyone, above.
#
# Off unless asked for. The queue turns it on with DF3_QUEUE_CHEAP=1 once a
# full pair of sweeps says so; a lane run by hand draws as a player would.
CHEAP_REFUSED_BY=""
for cheap_var in AO MSAA SHADOW SHADOWMAP SUN SOFTPARTICLES SCENE SHIELD UILOC \
        RMLSETTINGS TONEMAP HDRLIGHTMAP PBRCHAR LIGHTVOLUME CLUSTER MENULIGHT \
        WATER WATERFALL WATERMIRROR WATERSKY WATERSTAGES WATER_SHADER WEATHER FOG; do
    cheap_var="DF3_SMOKE_$cheap_var"
    if [ -n "${!cheap_var:-}" ] && [ "${!cheap_var}" != "0" ]; then
        CHEAP_REFUSED_BY="$cheap_var"
        break
    fi
done
CHEAP_ON=0
if [ "${DF3_SMOKE_CHEAP:-0}" = "1" ]; then
    if [ -n "$CHEAP_REFUSED_BY" ]; then
        echo "  cheap drawing: refused - $CHEAP_REFUSED_BY is about what it turns off"
    else
        CHEAP_ON=1
        printf '%s\n' "set r_ext_multisample 0" "set r_ambientOcclusion 0" \
            "set r_shadowMap 0" "set r_softParticles 0" "set r_refraction 0" \
            > "$RUN/base/autoexec_sp.cfg"
        echo "  cheap drawing: on (no MSAA, AO, shadow maps, soft particles, refraction)"
    fi
fi

ENGINE_ARGS=(
      "${IMAGE_THREADS_STEP[@]}"
      +set fs_basepath "$RUN" +set fs_homepath "$RUN/home"
      "${RETAIL_STEP[@]}"
      "${SOUND_STEP[@]}" +set com_errorDialog 0 +set con_notifytime 0
      "${CHAR_STEP[@]}"
      +set com_game "$COM_GAME"
      +set devMode 1 +set r_drawfog 0 +set com_maxfps "${DF3_SMOKE_MAXFPS:-30}"

      # THE HEAD-UP DISPLAY SAYS WHAT IT DREW. See the check further down.
      #
      # One argument and not a config, because it has to be on before the first
      # frame in EVERY lane: what it guards is the move of the whole display
      # into the client, and a guard that only watches one lane leaves the other
      # one to be found by a person looking at a screenshot.
      #
      # It costs almost nothing at run time - the line is printed when one of
      # the four numbers changes, not per frame - and the argument budget is why
      # that mattered enough to check: see the ceiling note below.
      # cl_hudTrace AND NOT cg_hudTrace: the trace moved to the client with the
      # display, and cgame's cvar went with the code it gated. The line it
      # prints is the same sentence, which was the whole contract of building
      # the trace before moving anything.
      +set cl_hudTrace 1

      # AND THE DISPLAY IS ON. It defaults to on now - there is no second
      # display to choose between, cgame draws none - so this is belt and
      # braces, and it is also the thing MUTATED to prove the check: set it to
      # 0 and nothing draws, so nothing traces, and the first arm fires.
      +set cl_hud 1
      # THE EYE IS PINNED OFF, and it is the same principle as fixedtime.
      #
      # r_autoExposure defaults to 1 in the game from 30 August (PBR-50): the
      # frame's own brightness sets the tone curve's exposure, and it takes a
      # few seconds about it, which is what makes looking away from a bright sky
      # and back feel like an eye. In a bench that is a disaster - it moves
      # every frame in every lane, by an amount that depends on what else
      # happened to be in shot and on how long the machine took to get there,
      # so ninety recorded numbers would become measurements of the exposure
      # rather than of what they were written for.
      #
      # A check pins what it is not about. The one lane that IS about it turns
      # it on itself, inside its own config, and turns it off again.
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
      +which ext_data/DF3_Tiers.txt +path
      +imagelist +wait 20 +quit )

# THE COMMAND LINE HAS A CEILING, AND THIS BENCH HAS REACHED IT FOUR TIMES.
#
# Com_ParseCommandLine keeps MAX_CONSOLE_LINES of them and counts the rest as
# dropped. What that costs is out of all proportion to what it is: the arguments
# lost are the LAST ones, the last one is +quit, so the run never stops and the
# report says the engine hung. It has happened with the fog lane, with the
# character shots, with the seam models, and with the script lane - and that
# fourth time stood for three runs at ceilings of 900, 1200 and 3600 seconds,
# because "the engine exited with 124" prints at the top of the report and the
# engine's own warning is a forbid check further down.
#
# THE ENGINE SAYS IT. Line 22 of a 3600-line log:
#
#   WARNING: the command line holds more than 96 +commands; the last 4 were
#            dropped and will not run
#
# and there is a forbid check for that exact string, and it fires, and it prints
# third. Being right in the wrong order is how a diagnosis costs three runs.
#
# So the count happens HERE, before anything is launched, where there is no
# timeout to blame and nothing else in the report to read first. The cap is read
# out of the engine's own source rather than written down twice, so the two
# cannot drift.
#
# The count is of arguments that BEGIN with +, which is a LOWER bound on what
# the engine will see: it splits on any + that is not inside quotes, so an
# argument carrying one in the middle costs a line there and not here. A lower
# bound is the right side for a guard to be wrong on - it never refuses a run
# that would have worked.
#
# The answer is never a bigger array. A cfg is one +command whatever is in it,
# and there are four worked examples of that in this file.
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
( cd "$RUN" && \
  DISPLAY="$DISPLAY_NUM" \
  XDG_RUNTIME_DIR="$RUN/xdg" \
  LP_NUM_THREADS="${LP_NUM_THREADS:-0}" \
  VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" \
  timeout -k 10 "${DF3_SMOKE_TIMEOUT:-1800}" "${WRAP[@]}" "./$(basename "$ENGINE")" \
      "${ENGINE_ARGS[@]}" ) > "$RUN/run.log" 2>&1
status=$?
set -e

fail=0
report() {
    echo "$1"
    fail=1
}

# THE INSTALL THAT RECEIVED NONE OF OUR DATA - DF3_SMOKE_MANIFEST=none.
#
# Since AST-27 (21.09) the manifest is the engine's probe for whether any of
# our data is here at all, so without it the engine refuses to start, by name,
# before it opens a window. This lane was written when the answer was a warm
# start and a report of what was missing; it went red the day the answer
# changed and nobody ran it until the sweep of 23.09. What it asserts now is
# the refusal: the message that says what was looked for and where, an error
# exit - not a clean quit, not a timeout, not a signal - and nothing else,
# because everything below this block is about an engine that is running.
if [ "${DF3_SMOKE_MANIFEST:-0}" = "none" ]; then
    grep -q "No game data found" "$RUN/run.log" \
        || report "the engine did not refuse to start without base/df3_manifest.txt"
    grep -q "Looked for base/df3_manifest.txt under:" "$RUN/run.log" \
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
#
# Every flat colour in this fixture used to be its own answer: a material said
# rgbGen const 0.12 and the check said rgb(30, 30, 30), because 0.12 times 255
# is 30 and the renderer wrote what it was given. It does not any more. The
# scene is lit in linear light, multiplied by an exposure, run through a tone
# curve and encoded to sRGB, and 0.12 comes out at 112.
#
# So the checks below say what the MATERIAL says and let tone.py work out the
# rest. That keeps two properties worth having: an expectation reads as the
# thing it is about - "the floor is the 0.12 grey its base pass alone gives" -
# and it follows the pipeline instead of having to be re-measured every time a
# default moves.
#
# It takes either form, 0..1 as a shader writes it or 0..255 as a check used to,
# and it is the same value in both: `tone 0.12,0.12,0.12`.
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
#
# There are three inputs, not two, and the third is easy to miss because it
# looks identical in the check: rgb(0, 255, 204) can be a targa or it can be an
# rgbGen const, and the two are not the same quantity of light. A texel is an
# ENCODED value and the sampler linearises it on the fetch, so 204 in a file is
# 0.604 of light where 0.8 in a shader is 0.8. Measured on the alpha-cut sheet:
# 214 out of a texture, 225 typed by hand, eleven levels apart.
tone_tex() {
    python3 "$HERE/tone.py" --decode --rgb "$1"
}

# The same, for something drawn on top of the world rather than in it.
#
# The interface is drawn AFTER the tone curve - vk_tonemap runs at the moment
# the frame stops being three-dimensional, so that a curve meant for the sky
# does not also dull the head-up display - and before the sRGB encode, which is
# the last thing that happens to any pixel. So a flat interface colour meets one
# of the three stages instead of all three.
#
# Worth being explicit about rather than letting the numbers be similar by luck:
# the two differ, and not by a little. A 0.8 fill is 231 through here and 225
# through the world; a 0.2 one is 124 here and 149 there. The curve lifts the
# darks and holds the brights back, which is what a curve is.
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
if [ "$CHEAP_ON" = "1" ] && ! grep -q 'MSAA: .*; using 1x' "$RUN/run.log"; then
    report "cheap drawing was asked for and the renderer never said \"using 1x\": \
autoexec_sp.cfg did not reach it"
fi

# The vertical-sync lane. See the INMAP_STEP block above.
#
# It counts the line the cheap path prints. The claim being made is "the
# renderer was NOT restarted", and a claim like that needs something positive to
# point at rather than an absence - vid_restart never prints this one.
#
# Counting "----- R_Init -----" was tried as the negative half and is not a
# usable observable: single player rebuilds the renderer for the menu, for each
# map, and once more for the map this fixture deliberately rejects, so a normal
# run prints it four times with no vertical sync involved at all. Measured
# before assuming.
# The resize lane. See the INMAP_STEP block above.
#
# tga_size.py prints the dimensions and fails on a mismatch; the point is that
# both frames are checked, so a resize that goes one way and never comes back
# fails as loudly as one that never happened.
# The multisample lane. See the INMAP_STEP block above.
#
# "MSAA: this device allows N, M; using Mx" is printed by vk_set_multisample, and
# the using-number
# is what the device actually granted. Three of them: once at startup, once for
# each change. Both values have to appear, because a rung that rebuilt the
# targets while leaving the sample count where it was would otherwise pass.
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
    #
    # They prove the setting reached it and the pipelines were rebuilt against a
    # different sample count, which was worth proving - the cvar was dead on
    # this renderer until it was moved onto the TARGETS rung. They do not prove
    # a single edge got softer.
    #
    # Two frames of one scene differing only in the sample count differ nowhere
    # except along edges: the inside of a surface is one colour whatever the
    # sample count is, and the silhouette against what is behind it is where the
    # extra samples land. So a count of differing pixels is the measurement, and
    # zero is the answer a renderer gives when multisampling is a number in a
    # log and nothing else.
    #
    # No box on the centre of mass - 0,0,1,1 - because edges are all over a
    # frame and where their weight falls is a fact about the fixture rather than
    # about multisampling. The floor is what carries the claim.
    #
    # --threshold 1, AND THAT IS THE WHOLE POINT OF THE CHECK. The default is
    # forty, which is right for the questions this tool was written for - did a
    # crosshair appear, did a model move - and wrong for this one. An
    # antialiased edge pixel is a blend of the two colours either side of it,
    # and most of those blends are a few units from the colour they replaced.
    # Measured on this fixture: 1650 pixels differ at all, and 408 of them
    # differ by more than forty. A check at the default would have been reading
    # the loudest quarter of the answer and calling it the answer.
    local a="$RUN/home/$HOME_DATA_NAME/screenshots/df3_msaa_off.tga"
    local b="$RUN/home/$HOME_DATA_NAME/screenshots/df3_msaa_on.tga"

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
    #
    # THE ROOM HAS AN ALPHA-TESTED SHEET IN FRONT OF THE CAMERA, and it is the
    # first alpha-tested surface this bench has ever drawn. Grepped before it was written: not one material in
    # the fixture and not one in the shipped assets said alphaFunc, so
    # frag_spec_data.alpha_test_func was zero for every pipeline ever built here
    # and the permutation that discards a fragment on its alpha had never been
    # compiled. This lane is what makes it exist.
    #
    # THE STATE IT CANNOT DO ANYTHING IN is checked as well, and separately. The
    # setting needs more than one sample per pixel, so at 1x the honest answer
    # is a refusal that says why - and without this clause a renderer that
    # silently ignored the cvar in every state would pass on the line above.
    require 'alpha to coverage: on'
    require 'alpha to coverage: off - it needs more than one sample per pixel'

    local a2coff c d
    a2coff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_msaa_a2c_off.tga"
    c="$RUN/home/$HOME_DATA_NAME/screenshots/df3_msaa_a2c.tga"
    d="$RUN/home/$HOME_DATA_NAME/screenshots/df3_msaa_a2c_back.tga"

    # THE ALPHA-TESTED SHEET IS IN THE PICTURE, said before anything is
    # measured about it. Teal is its colour and nothing else in this fixture
    # wears it, so this is also the check that the material loaded at all: a
    # material that fails to parse falls back to the default one, which is not
    # teal. Measured, thirty thousand pixels of it.
    #
    # This clause exists because both of the ones below pass when the surface is
    # absent - two frames of a room with nothing in it are the same frame, and
    # "the same frame" is what the return check WANTS. The first shape of this
    # lane hung the sheet where the camera could not see it and every other
    # check went green.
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
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_resized.tga" 2>/dev/null )"

    if [ "$w" != "800" ] || [ "$h" != "600" ]; then
        report "the window did not resize: the frame is ${w}x${h} and should be \
800x600. r_mode is no longer latched, so nothing was waiting for a vid_restart - \
either WIN_Resize refused the mode or the swapchain was not rebuilt against it"
    fi

    read -r w h <<< "$( python3 "$HERE/tga_size.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_resized_back.tga" 2>/dev/null )"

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
    off="$RUN/home/$HOME_DATA_NAME/screenshots/df3_rendersize_off.tga"
    half="$RUN/home/$HOME_DATA_NAME/screenshots/df3_rendersize_half.tga"
    back="$RUN/home/$HOME_DATA_NAME/screenshots/df3_rendersize_back.tga"
    ss="$RUN/home/$HOME_DATA_NAME/screenshots/df3_rendersize_ss.tga"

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
#
# doc_box <x> <y> <w> <h> [slack]
#
# The numbers come from inspector_rect, so a check written with this follows the
# screen when the screen is redesigned - which these screens will be. Writing
# 0.21,0.19,0.79,0.24 by hand works exactly once, and the next person to move a
# row gets a failure that names pixels instead of the row that moved.
#
# THE CONTEXT'S SIZE IS READ FROM THE LOG, not written down here.
#
# This used to be arithmetic: the document is 640x480, the window is 1280x720,
# so the frame is 1.5 times the document and sits at x = (1280 - 960) / 2. Every
# term of that was true and the whole of it stopped being true the day the
# interface was laid out in the window's shape instead of a 4:3 picture inside
# it - and it failed by reporting that a click had changed pixels a hundred and
# fifty across from the row it clicked, which reads as a redraw bug.
#
# The engine prints "RmlUi: context WxH, window WxH" whenever either moves, so
# the mapping is now a measurement of the run rather than a belief about it, and
# there is no offset left to get wrong: the context covers the window.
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
#
# vk_debug used to echo every line through Com_Printf, which is the console and
# the notify area both - so the renderer's running commentary was painted over
# the top left of the game in every build that has the trace compiled in, which
# since the default went to ON is every build we ship. See the commit "a trace
# goes in the log, not on the picture".
#
# Nothing here was watching for that. What found it was the crosshair check,
# which counted 2800 pixels of cyan text and concluded that the crosshair was
# the wrong shape - a report that was wrong about the right frame. That check is
# cropped to the middle of the screen now and would not find it again, so this
# is the check that has to.
#
# BOTH HALVES, because either alone passes on a mistake:
#
#   the trace has to BE somewhere - a run that wrote nothing to vk_log.log has
#   the trace compiled out, and then "none of it is on the console" is true of
#   nothing;
#
#   and none of it may be on the console. A SAMPLE rather than one line, and
#   that is not caution, it is measured: the first line of the trace is
#   "----- R_Init -----", which the console says as well, for its own reasons.
#   One witness turned out to be a coincidence, so the witness is thirty lines
#   spread through the file and the verdict is how many of them turn up.
#   Measured: none of thirty with the trace where it belongs, and it would be
#   thirty of thirty with the echo back. A quarter is where the line is drawn,
#   and neither state lands anywhere near it.
#
# Taken from the data rather than from a message written down here, so this
# keeps working when somebody changes what the renderer says. Fixed-string,
# because a trace line is full of punctuation and half of it means something to
# grep.

# WHAT THE FRAME IS CLEARED TO, and it is two different answers in one run.
#
# Reported from a real build: "a white or grey sheet over the whole window for a
# second before a transition between a video, a cutscene and the game".
# Measured on that machine, on the frame after a disconnect: 144 in every
# channel across the whole fitted frame, fading over the next dozen frames as
# the front screen faded in over it. That is the renderer's clear colour, 0.75
# in every channel - upstream's "nobody drew this" marker, which inside a map
# marks the sky you cannot see and outside one marks every pixel.
#
# ASKED IN WORDS RATHER THAN IN A PICTURE, and that is not the easy way out:
# there is no frame on this bench where the answer is visible. The fixture's
# front screen is opaque from the frame it appears on - measured, four frames
# in, 99.4 per cent of the window is the screen's own colour and not one pixel
# of it is the clear - and every other state has cgame drawing over the whole
# window. The gap a player sees is between two of those states and the bench
# never stands in it.
#
# What can be pinned is the decision, and both halves of it in one run: every
# run starts at the front end with no map and then loads one, so a renderer
# that answers correctly says both of these and one that has lost the rule says
# one of them twice.
#
# NOT ON A LANE THAT HAS SET r_fastsky, and that caught one out. DF3_SMOKE_MAP
# forces DF3_SMOKE_PLAIN, and PLAIN sets r_fastsky 1 - which is the FIRST thing
# the colour is decided by, so those runs answer "r_fastsky says so" both times
# and neither line below is true of them. The rule is unchanged there and the
# question is simply not this one.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ]; then
    require 'clear colour: 0.00 0.00 0.00, there is no map'
    require 'clear colour: 0.75 0.75 0.75, and a map with nothing to say about it'
fi

# WHICH OF THE TWO SHUTDOWNS THIS RUN TOOK, said out loud.
#
# There are two now and the difference is deliberate: a run that is ENDING
# leaves the device, the surface and the instance to the operating system,
# because destroying the device faults inside the NVIDIA driver once the window
# has covered the display with tearing allowed - measured, and the note in
# vk_shutdown carries the numbers. A vid_restart comes back and therefore has
# to destroy for real.
#
# Neither of those is visible in a picture and both are one line of code away
# from being silently swapped, which is exactly the kind of change that gets
# made while tidying. So the line each path prints is required: every run quits,
# so every run must say it left the device alone.
require 'vk_shutdown: leaving the device to the operating system'

# A NAME WITH A CAPITAL IN IT, asked for after the last screenshot.
#
# Inside a pk3 a lookup is case-insensitive - the hash is built from a
# lowercased name - and a loose file is opened with fopen, which on this
# filesystem is not. That difference is invisible to every packed install and
# total on an extracted one: counted over the retail Academy entity lumps,
# ICARUS script names only, six of eight maps name at least one script with a
# capital in it and hoth2 names twenty-five. Those twenty-five never ran, on a
# map this bench has been measuring against, without one line of complaint.
#
# ext_data/df3_tiers.txt is asked for as ext_data/DF3_Tiers.txt: it ships loose
# under base, it is in no pak - so the case-insensitive pak branch cannot
# answer for it - and nothing else in the run reads it, so this costs a file
# open at the very end of a run and changes no frame.
#
# TWO LINES AND NOT ONE. "found at" alone passes on a filesystem that is not
# case-sensitive at all, which is every Windows machine this could be run on;
# the fallback line is the one that says our code did the work. Together they
# say the file was found AND that finding it took the fold.
#
# ASKED ONLY WHERE THE FILE IS ACTUALLY LOOSE, and the condition is the file
# itself rather than a list of lanes. Two lanes have neither half of what this
# needs: smokemanifest is an install that received some of what the build
# produced and not the rest, so SHIP_BUILD_DATA is zero and the file never
# arrives; smokepak packs the fixture into a pk3 and deletes what it packed, so
# the file exists but the loose branch is not the one that answers for it. Both
# went red for three checks that were describing their own fixture rather than
# the code the checks are about.
#
# Testing for the file says both of those in one line and stays true for the
# next lane that rearranges the install, which a list of lane names would not.
if [ -f "$RUN/base/ext_data/df3_tiers.txt" ]; then
    require 'File "ext_data/DF3_Tiers.txt" found at'
    require 'was only found in lower case'
    require 'loose file(s) were only found in lower case'
fi

# AND THE TWO KINDS OF RESTART, on the lane that does both.
#
# A plain vid_restart keeps the device and rebuilds everything on it; a restart
# that follows a change to one of the four settings the device is made of takes
# the device apart as well. Both happen in this lane, in that order, and all
# four lines are required - because each one alone is satisfied by an engine
# that has lost the distinction in the other direction. An engine that always
# keeps the device would never apply r_hdr; one that always destroys it is the
# one that crashes on the hardware this was written for.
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
#
# That reads backwards until you know what it is for. The offset is a defect and
# the two halves of the fix are what deal with it; what this lane is for is the
# CONDITION - a loading screen that has taken four handles before the map asks
# for its first - because without it index and handle agree by accident and the
# fix underneath is being exercised against a case that never arises. Every lane
# in this bench was in exactly that position until now.
#
# So: the diagnostic must fire, the numbers must differ by four - the same four a
# log from a real installation reported - and the renumber pass must then act on
# both skins. If a future change makes the offset go away here, this lane says so
# loudly, because an offset that has quietly stopped happening means the fix is
# no longer being tested rather than that the defect is gone.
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
    #
    # Two settings reach it - the switch and the amount - and each is asked in
    # turn, so a rebuild at one sample has to happen twice. Once is what a build
    # that ignores anisotropy still produces if anything else rebuilt the cache
    # for it, which is exactly what happened here: with the filter-mode change
    # AFTER these instead of before, the first anisotropy change inherited a
    # rebuild from a stale filter comparison and the mutation walked through.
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
    aniso_on="$RUN/home/$HOME_DATA_NAME/screenshots/df3_aniso_on.tga"
    aniso_restored="$RUN/home/$HOME_DATA_NAME/screenshots/df3_aniso_restored.tga"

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
    mipcolour="$RUN/home/$HOME_DATA_NAME/screenshots/df3_mipcolour.tga"
    mipplain="$RUN/home/$HOME_DATA_NAME/screenshots/df3_mipplain.tga"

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

if [ "${DF3_SMOKE_DGLOW:-0}" = "1" ]; then
    require 'Wrote screenshots/df3_dglow_on.tga'
    require 'Wrote screenshots/df3_dglow_off.tga'

    on=$( grep -c 'dynamic glow: on' "$RUN/run.log" || true )
    off=$( grep -c 'dynamic glow: off' "$RUN/run.log" || true )

    if [ "$on" -lt 1 ]; then
        report "r_DynamicGlow 1 did not reach the renderer: no run reported \
\"dynamic glow: on\". The attachments the glow passes name are created from \
vk.dglowActive, so a change that does not rebuild them changes nothing"
    fi

    if [ "$off" -lt 2 ]; then
        report "\"dynamic glow: off\" was reported $off time(s) and should be \
twice - once at startup and once on the way back"
    fi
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
    bloomshots="$RUN/home/$HOME_DATA_NAME/screenshots"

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
        # second frame has to be, and bloom adds light. The middle of the frame
        # rather than the whole of it - and that is true again now the frame is
        # not being whitened; at the old intensity the corner moved further than
        # the middle did.
        #
        # A WINDOW AND NOT A FLOOR. A floor alone is satisfied by the frame
        # going white, which is exactly what satisfied it. Measured: -9.87 here,
        # -31.57 at the intensity this lane used to ask for, and nought with no
        # bloom at all. The window fails from above on the first and from below
        # on the second.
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

    scene="$RUN/home/$HOME_DATA_NAME/screenshots"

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
    #
    # Two statements survive onto any map at all, and they are worth having
    # because between them they catch a term that is not there: it found
    # SOMETHING - a real room has occlusion in it and a term that is one
    # everywhere is a term that did not run - and it did not find EVERYTHING,
    # which is what a march with its horizons upside down produces. Neither is a
    # measurement of quality; the frames are for that.
    AO_SHOTS="$RUN/home/$HOME_DATA_NAME/screenshots"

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
    AO_SHOTS="$RUN/home/$HOME_DATA_NAME/screenshots"

    # The renderer said what it was doing, in both states. The second line is
    # the rung: r_ambientOcclusion decides whether an attachment, a render pass
    # and a pipeline exist, so changing it rebuilds the targets.
    require 'ambient occlusion: on, 3 slice(s) of 6 step(s), radius 8'
    require 'ambient occlusion: off'

    # AN UNOCCLUDED SURFACE READS EXACTLY ONE, at any orientation, and this is
    # the one check that matters most in this lane.
    #
    # It is not a sanity check, it is the property the method is built on: the
    # slice integral is solved in closed form, so a flat wall with nothing in
    # front of it has to come out at the top of the range and not near it.
    # Every mistake this technique invites - a normal that disagrees with the
    # depth it was derived from, the slice weight left out, a horizon clamped on
    # the wrong side of the surface - draws a perfectly convincing picture with
    # dark corners and a floor that is quietly nine tenths lit. The reference
    # implementation of this algorithm made two of them and both were found on
    # this number.
    #
    # The whole box and not most of it: measured, 146944 of 146944.
    if ! python3 "$HERE/tga_box_spread.py" "$AO_SHOTS/df3_ao_wall.tga" \
            0.3,0.3,0.7,0.7 l 254 255 --min 0.999; then
        report "a flat wall with nothing in front of it does not read one: the \
occlusion integral is biased, and a biased visibility term darkens everything \
in the game by a little rather than corners by a lot"
    fi

    # AND A CORNER DOES NOT. The same room from the same place with the radius
    # shrunk to a pixel or two is the reference, which is a better one than
    # another view would be: identical geometry, identical camera, one number
    # changed.
    #
    # Measured, 7.07 levels darker over the box - and the mean is the weakest of
    # the three statements below, because most of the box is open wall and the
    # term is right to leave it alone. It is here for the case the other two
    # cannot see: a term that darkened the corners correctly AND everything else
    # slightly would satisfy both of them.
    if ! python3 "$HERE/tga_mean_delta.py" "$AO_SHOTS/df3_ao_corner.tga" \
            "$AO_SHOTS/df3_ao_tiny.tga" 0.25,0.25,0.75,0.75 l --light-ui --max -3; then
        report "the occlusion term at the working radius is no darker than the \
same frame with the radius shrunk to a pixel, so the march is finding no \
horizons and the term is one everywhere"
    fi

    # AND IT IS DARK WHERE THE ROOM FOLDS, not dim over the whole picture.
    #
    # A twentieth of this box is below three quarters of the range, and that is
    # the room's own shape: the two vertical seams where the far wall meets the
    # side walls, and the horizontal one where it meets the floor. A term spread
    # evenly over the frame would pass the mean above and fail here, which is
    # the point of having both - the first says the picture got darker and this
    # one says the darkness has edges. Measured, 0.0495.
    # In light, and --light-UI, which is the distinction that matters here.
    #
    # What these boxes hold is the occlusion TERM, drawn by vk_ao_debug - and
    # vk_ao_debug runs after vk_tonemap, deliberately, so that a debug view of a
    # quantity is not itself tone mapped. So the only thing between the term and
    # the file is the sRGB encode, and undoing the curve as well would be
    # answering a question nobody asked. Read as levels the term's dark end
    # moves anyway, because the encode lifts the darks hardest - which is
    # exactly the part of the frame this check is about.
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
    #
    # Turning on the spot changes nothing about a world point: the geometry, the
    # distances and the ray from the eye to that point are what they were, so
    # the occlusion there is what it was. Everything in the slice geometry that
    # is measured against the SCREEN instead of across the view ray breaks
    # exactly this invariance, and breaks it NOWHERE ELSE - at the centre of the
    # frame the screen plane and the plane across the view ray are the same
    # plane, so a frame taken looking straight at something cannot tell the two
    # apart however carefully it is measured.
    #
    # That is not a guess. Six mutations were run against this lane at the point
    # it was written; four were caught by the checks above and two were not, and
    # both of the two were this: the slice weight deleted, and the slice
    # direction left in the screen plane. With the direction built as it is now
    # those two mutations are the same mutation - the screen directions all have
    # the same length, so dropping the projection makes the weight a constant -
    # and this shot is what sees it.
    #
    # THE WINDOW IS 0.025 WIDE AND THE BOUND IS INSIDE IT, which the margin
    # census asked about and this is the answer. Both readings of this frame
    # were run again with the slice weight deleted:
    #
    #                     healthy   the mutation   bound
    #     spread here      0.0976       0.0729      0.08
    #     level below     -24.56       -22.59      -23
    #
    # So it convicts - both go red - and the whole separation between health and
    # the defect is a quarter of a hundredth of spread and two levels. It is a
    # TIGHT check by nature rather than by carelessness, and the number to watch
    # is the drift between trees: the 0.0926 and the 24.10 in these comments
    # were measured on the tree this was written on, and the same shader on the
    # tree it was re-measured on reads 0.0976 and 24.56 - about a quarter of the
    # margin on the healthy side, both times.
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
    #
    # The cost of this technique is slices times steps, and the noise is what
    # those taps buy: three slices of six steps is thirty-six samples of an
    # integral, and thirty-six samples of anything is a speckled answer. The
    # blur averages twenty-five NEIGHBOURS, each of which marched its own set of
    # directions - so it is not a smoothing filter, it is the same measurement
    # taken twenty-five times, and what it removes is variance rather than
    # detail.
    #
    # Roughness is the mean step between horizontally adjacent pixels, and it is
    # the instrument that can tell those two apart. Measured on the same frame:
    # 1.83 with the blur and 6.32 without it, and the MEAN of the box is 247.41
    # either way - the term did not move, its noise did.
    #
    # The floor matters as much as the ceiling. A term flattened to a constant
    # is perfectly smooth, and "not noisy" and "not there" must not be the same
    # answer; the corner frame has three seams across it and cannot be flat.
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
    #
    # Everything above photographs r_aoDebug - the term on its own, which is the
    # right instrument for asking whether it is correct and no instrument at all
    # for asking whether it is applied. A renderer that computed a perfect
    # occlusion term and multiplied it into nothing passes every one of them.
    #
    # Measured 2.45 LEVELS darker over the box when the renderer wrote what it
    # computed, and 78964 pixels of the frame different.
    #
    # In LIGHT, which is the quantity occlusion is about - it multiplies the
    # light reaching a surface - the same frames are 1.40 apart. The bar moves
    # with the units: it was 1.5 against 2.45, so about three fifths of what the
    # working term produces, and 0.85 against 1.40 is the same fraction. What it
    # guards against is a term that is computed and multiplied into nothing,
    # which reads 0.00 and not 0.85.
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
    #
    # This is the claim the default rests on and it is a claim about a
    # PICTURE, so it is asked of two pictures: the corner computed small and
    # stretched, and the same corner computed at the size of the frame. One
    # number changed between them and nothing else - same room, same camera,
    # same radius, same slices.
    #
    # THE RENDERER SAID WHICH SIZE IT WAS AT, both times. Without this the two
    # frames could be identical because the setting did nothing, which is the
    # commonest way a comparison like this passes: r_aoHalf is on the TARGETS
    # rung, and a rung that failed to rebuild would leave the old attachment in
    # place and photograph it twice.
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
    #
    # Measured on the same pair: the mean absolute difference is 0.46 levels,
    # ninety-nine per cent of the frame is within twelve, and the worst pixel in
    # the picture is out by forty-three - all of them on the three seams, where
    # a half-sized term is being stretched across the sharpest edge it has.
    # Forty-eight is that worst pixel with room over it.
    #
    # This is the check that would catch a stretch that is off by a pixel or by
    # a factor: a term sampled from the wrong quarter of the depth buffer reads
    # plausibly and is out by a hundred levels over most of the frame.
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
    #
    # R_AddEntitySurface had no case for RT_CLOUDS and its default was
    # Com_Error( ERR_DROP, "Bad reType" ), so a map with an fx_cloudlayer in it
    # did not draw the layer wrong, it threw the player back to the menu. The
    # same for RT_LATHE, which Jedi Outcast's cgame submits for the Galak Mech
    # shield.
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

if [ "${DF3_SMOKE_SHADOW:-0}" = "1" ]; then
    # The message the renderer prints when it is handed a polygon and no
    # material. Every other lane produces it, hundreds of times; this one must
    # not produce it once.
    forbid 'RE_AddPolyToScene: no shader'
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

    # AND THE SECOND POINT IS REFUSED. One point per visit is the whole of the
    # retail rule this is a port of, and without this line a screen that spends
    # every click passes everything else here.
    require 'force: the point is already spent'

    # AND GIVEN BACK, which is the state that makes the refusal survivable.
    require 'force: power 0 given back, level 2'

    # Never the level Jump would be at if the refused click had gone through.
    forbid 'force: power 1 is level'

    # THE TIER HUB, against two maps on the disk and neither of them finished.
    #
    # BOTH NUMBERS ARE CLAIMS, and the second fixture map exists for the first
    # of them. t1_smokeb was built by make_test_bsp.py and then named by no
    # `map` command and no check anywhere in this file - a fixture compiled for
    # a claim nobody made. A screen that hard-coded a single row passed the
    # whole lane.
    #
    #   2 mission(s)   the screen enumerated the install rather than printing
    #                  what it was told. One would mean it found only the map
    #                  it was pointed at; none would mean it is not reading the
    #                  disk at all.
    #   0 finished     an empty tiers_complete produces nothing finished. This
    #                  is asserted rather than assumed: a hub that counted a
    #                  mission complete on an empty list would open the way
    #                  onward to a player who had not been there.
    #
    # And the tier is the first because that is what "no progress" means, not
    # because the number happened to come out right.
    #
    # MUTATION - build only t1_smokea: the line reads "1 mission(s)" and THIS
    # check is the only one that fails. The map_t1_smokea row check still
    # passes, because it asks about the map that stayed.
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
    CFG_DIR="$RUN/home/$HOME_DATA_NAME"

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
    npcs=$( grep -c ':ET_PLAYER           NPC$' "$RUN/run.log" || true )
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
#
# Every lane drives the engine from +commands and from cfg files it writes
# itself, so a name that nothing answers is a step of the lane that did not
# happen - and the lane goes on to judge frames that were never taken under the
# conditions it thinks it set. df3_sun.cfg was in exactly that state and was
# green for weeks: its first setviewpos landed before the client existed, and it
# passed because the position it asked for happened to be the spawn point.
#
# TWO SHAPES, AND THE FIRST VERSION OF THIS CAUGHT ONE:
#
#   client, cl_main.cpp        Unknown command "x"      quoted
#   game module, g_cmds.cpp    Unknown command x        not quoted
#
# So the text stops before the quote. Today the second shape is protection
# rather than an open defect - the game module answers all 45 names in gcmds[]
# for Academy and all 33 for Outcast, measured - but the cost of covering it is
# this one character.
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
forbid 'too long in external ITEMS.DAT'
forbid 'too long in external WEAPONS.DAT'

# THE GRID'S OWN SHIFT, AND WHY IT IS A DIFFERENCE AND NOT A TOTAL.
#
# R_ColorShiftLightingBytes counts every texel it scales into two file-scope
# totals, and four places call it: the lightmap's byte path, the vertex colours
# of every surface, the two patch loaders, and every cell of the light grid.
# R_LoadSurfaces has already run by the time the grid is shifted, so the raw
# totals at that point are this map's vertex colours PLUS this map's grid - and
# on the second map they would carry the first map's as well, because the
# counters used to be cleared at the bottom of R_LoadLightmaps, which is the
# middle of the load and not the end of it.
#
# So the grid reports the DIFFERENCE across its own two loops, and this is the
# check on that. NOT "the number is four": the fixtures do not all have the same
# grid, and writing the fixture's number here made this lane's own arithmetic
# into an assertion about somebody else's map - which is how it went red on the
# fog lane and nowhere else. The claim that holds for every map is:
#
#   the two "lightgrid shift:" lines of a map say the same number as the
#   "lightgrid bake:" line of that same map, which is its own sample count
#
# A total instead of a difference is larger than the bake on the first map and
# larger again on the second.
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

require 'selected physical device'
require 'VK_RENDERER:'
# The shadow atlas exists, at the tile size it was asked for and with twelve
# tiles in it - two cubes, because it holds two lights.
#
# The line is checked in every lane and not only in the one that photographs a
# shadow, because an attachment, a render pass and a framebuffer that nothing
# uses are invisible in every frame this bench takes, and this is where they are
# noticed missing. The GRID is named as well as the tile: dropping to a single
# face would leave the tile size right and the atlas wrong, and no picture in any
# other lane would say so.
#
# It said six tiles until the atlas learned to hold more than one light, and
# twelve until the sun was given a block of its own. Every number is in the line
# for that reason - eighteen tiles of 1024 for two lights and a sun is one
# arrangement of an image, and twelve of 1280 would be another, and they are not
# the same picture even where they are near enough the same number of bytes.
#
# The sun's block is counted separately from the lights and not folded into
# them, because the two are filled by different code from different lists: a
# number that covered both would go on being right while one of them stopped
# happening.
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
require 'Common Initialization Complete'
if [ "${DF3_SMOKE_NO_SHADERS:-0}" = "1" ]; then
    require 'no .shader files found'
fi
if [ "${DF3_SMOKE_SOUND:-0}" = "1" ]; then
    # The device opened. SNDDMA_Init prints this only after SDL_OpenAudioDevice
    # returned a handle, so a driver that failed to come up would not reach it.
    require 'SDL audio driver is "dummy"'
    # And the ambient set language, absent from the fixture, is a warning rather
    # than the ERR_FATAL it was: the run has to get past it to reach the map.
    require 'no ambient sound sets in sound/sound.txt'
fi
require 'Wrote screenshots/df3_smoke.tga'
base_block && require 'Wrote screenshots/df3_console.tga'

# The console as a document. See the note beside CONSOLE_STEP.
#
# Only where the documents were shipped into the run. The manifest lane
# deliberately withholds base/rml - it is a lane about an install that received
# some of what the build produced and not the rest - and there the console falls
# back to drawing itself the old way, which is the designed behaviour and the
# reason the old console is still in the tree. Demanding a document there would
# be demanding that the fallback not work.
if base_block && [ "$SHIP_BUILD_DATA" = "1" ]; then
    # It IS a document. Without this every check below is vacuously true on a
    # run where rml/console.rml did not load, because the commands would answer
    # "no document is up" and nothing would demand otherwise.
    require 'inspector_rect: input at'

    # AND THE POINTER IS VISIBLE, which for a long time it was not.
    #
    # It was a white rectangle drawn over a panel that is white, so the console
    # took the mouse and nothing appeared to move. It is an arrow out of the
    # shape sheet now, drawn twice - dark and a pixel larger underneath, white
    # on top - so it reads on a light background by its DARK RIM and on a dark
    # one by its white face, and one of those is always true.
    #
    # Which is why the box is the size it is. The first version of this check
    # was 77x50 and started at y 0.50, and it passed with the dark pass mutated
    # to white: the box caught the console panel's own bottom border, twelve
    # rows of dark that swamped a rim of a hundred and six pixels. 247 against
    # 249 - the mutant moved the number by two and the check wanted three.
    #
    # 26x27, on the arrow and nothing else. The FIRST box is the control - a
    # piece of empty panel - and the second is the arrow, which is the opposite
    # of what the argument order suggests and is written down because it cost a
    # reading.
    #
    # THE NUMBERS MOVED WHEN THE OLD INTERFACE WENT, and that is what they were
    # measuring. Behind the console at the front menu used to be the old menu
    # system's white page, and the arrow showed against it as a small dip: 255.0
    # of panel against 242.6 of arrow, a difference of twelve, so the check
    # wanted between six and twenty-five. The page behind it now is the new
    # front menu and it is nearly black - 9.5 - so the same arrow is a rise to
    # 63.9 instead, a difference of fifty-four.
    #
    # The claim is unchanged and so is what breaks it: a pointer drawn in the
    # panel's own colour, or not drawn at all, puts the two boxes together and
    # the difference at nothing. The window is wide because the arrow's face is
    # white against whatever the screen behind the console happens to be, and
    # narrowing it would make this a check about the front menu's colour.
    #
    # --light-ui, and the qualifier matters. The console and its pointer are
    # drawn over the world rather than in it, so the only thing between them and
    # a screenshot is the sRGB encode - no exposure and no tone curve. Undoing
    # that is what keeps these two numbers the ones they were measured as: the
    # encode lifts a nearly-black panel a great deal more than it lifts a white
    # arrow, and read as levels the gap between them shrank from 23 to 19 in the
    # wide lane the day the encode reached a screenshot. Neither the panel nor
    # the pointer changed.
    if ! python3 "$HERE/tga_box_delta.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_console.tga" \
            0.453125,0.50417,0.4734375,0.54167 \
            0.5,0.50417,0.5203125,0.54167 l --light-ui --min 20.0 --max 120.0; then
        report "the pointer is not on the console panel, or it is drawn in the \
same white as the panel - which is what it was before it was an arrow, and what \
made the console look as though it had stopped taking the mouse"
    fi

    # Every tab inside the screen. A box whose right edge is past the context is
    # off the screen - which is exactly what a drawer that stopped halfway
    # produced, and what no screenshot could show because the missing tab looked
    # like a missing entry in a list.
    #
    # THE WIDTH IS READ, not written down. It used to be the literal 640 the
    # documents were laid out in, and that stopped being the interface's width
    # the day the context became the shape of the window: on the bench it is 853
    # now, and every tab of a full-width console panel was reported as having
    # overshot a screen it was comfortably inside.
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
    #
    # Two half measures came before this one and both are worth remembering:
    # the panel's rows greyed while cheats were off, and then the panel slid off
    # the edge with its rows still in the document - which this bench caught by
    # asking for one of them with the mode off and getting a rectangle back. The
    # console is a developer tool; either it is offered or it is not.
    #
    # So the check is on the CONSOLE and not on the drawer: with the mode off,
    # toggleconsole says why and opens nothing, and the ask that follows finds
    # no document at all.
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
#
# df3_wiping is photographed twelve ticks after the map command, which is as
# early as a frame can be had - the whole reason it exists is that the wipe is a
# moment when the renderer is drawing over a world that is still arriving. It
# is the twin of df3_wiped below and had no line of its own, so a run that
# crashed or hung in that moment would have failed for some later reason, or
# not at all.
#
# One line, and the same claim its twin has carried since the beginning: the
# file was written.
require 'Wrote screenshots/df3_wiping.tga'
require 'Wrote screenshots/df3_wiped.tga'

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
    require 'Wrote screenshots/df3_inmap.tga'
    require 'Server: df3_room'
fi

# Inside the zone the wind is the zone's; outside it there is none. Both are
# checked, because a query that ignored its argument would pass the first.
if [ "${DF3_SMOKE_WEATHER:-1}" = "1" ]; then
    require 'windat 0 0 0: speed 800.0 dir 0.00 1.00 0.00'
    require 'windat 5000 5000 5000: speed 0.0'
fi

# All twenty-two lighting debug views, photographed.
#
# One of them was photographed before this and the other twenty-one had never
# run here at all: r_debugView selects a term inside the lighting shader, so
# each is a branch that either executes or does not. The lane asserts the honest
# part - that every one of them draws a picture rather than a flat colour, and
# that the engine has as many views as this script names.
#
# What it does NOT assert, and why, because the attempt is worth writing down:
# the frames were going to be compared to each other, on the grounds that a mode
# which never reaches the shader draws exactly what its neighbour draws. Three
# things came out of trying it.
#
#   On the plain fixture room all twenty-two frames were BYTE-IDENTICAL. The
#   views live inside the PBR branch of gen_frag and that room never reaches it,
#   which is why this lane rides on the physical-map fixture instead.
#
#   On that fixture the grouping moved with WHERE IN THE RUN the views were
#   taken: thirteen groups in the middle of the sequence, seven at the end,
#   five with a headlight of the lane's own added.
#
#   And the mutation settled it: with renderMode nailed to zero in
#   vk_shade_geometry.cpp - so that every frame must be the same picture - the
#   grouping barely moved. The frames differ because the scene is still
#   settling, not because the mode changed. A comparison between them is
#   measuring the schedule.
#
# So the grouping is printed and not gated. Making it mean something needs a
# still scene, which is DBG-01. The mutation above was caught anyway, by the
# roughness levels the physical-map checks already measure.
if [ "${DF3_SMOKE_DEBUGVIEWS:-0}" = "1" ]; then
    require 'debugview: 22 view(s) besides off'

    DV_SHOTS=()
    for view in $DF3_DEBUG_VIEWS; do
        DV_SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_dv_$view.tga"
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
    else
        echo "  how the debug views group today, for DBG-01:"
        python3 "$HERE/tga_distinct.py" "${DV_SHOTS[@]}" || true
    fi
fi

# The ceiling itself, named in the log rather than only in the header. A report
# that says "it worked" without saying how close it came is a ceiling nobody
# notices approaching - and this one was reached from below, by two cvars.
if [ "${DF3_SMOKE_ALLTARGETS:-0}" = "1" ]; then
    # Thirty-seven since the occlusion term arrived: it takes one attachment
    # and its blur takes another, and neither was in the count when they were
    # written - which this lane found by the renderer refusing to start. The
    # number is spelled out here on purpose, so that raising the ceiling is a
    # change somebody had to make twice.
    require 'attachment(s), the pool holds 37'
fi

# A DOCUMENT REACHED THE FRAME.
#
# The library being linked says nothing about whether anything can be drawn with
# it, and the two interfaces underneath - the render interface and the font
# engine - are the parts that can be silently wrong. So the lane turns on a
# built-in document of two boxes and a line of text and looks for all three in
# the picture.
#
# The numbers are arithmetic, not observations, and the arithmetic changed the
# day the interface stopped being a 4:3 picture inside the window.
#
# It was: the document lays out in 640x480, the bench window is 1280x720, so the
# fitted frame is 960x720 at x 160 and the scale is 1.5. It is now: the document
# lays out in the window's own shape, 853x480 on this bench, and the scale is
# still 1.5 - but there is no 160 to add any more, because there is no frame to
# be inside of. Everything is 160 pixels further left, and this lane said so.
#
# A box declared 120x60 is therefore 180x90 = 16200 pixels, unchanged, and its
# centre is at 100*1.5 / 1280 = 0.117 across and 70*1.5 / 720 = 0.146 down.
#
# The document is NOT wrapped in the 16:9 stage the menu screens use, and that
# is deliberate: what this lane measures is a box landing where its own left and
# top say it should, in the context, with nothing in between. A stage would put
# a second piece of arithmetic between the declaration and the pixel.
#
# The green box is 200x40 = 300x60 = 18000 by the same arithmetic and measures
# 17340, and the missing 660 are the text drawn on top of it - which is why the
# text's own colour is checked separately and checked to be INSIDE that box. A
# render interface that dropped the text would leave the green box perfect.
if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    require 'RmlUi: test document shown'

    RMLSHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_smoke.tga"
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
        # The text, and inside the box it sits on. A font engine that laid the
        # string out at the wrong scale still puts pixels somewhere.
        # --tol, because these are GLYPHS. The encode is not linear, so the
        # antialiased edge of a letter no longer lands on the same value it
        # used to, and a count of pixels that are exactly one colour becomes a
        # count of how much of each letter is its middle. Measured: 200-odd
        # exact pixels became 177. Four levels of slack puts the edge back
        # without letting anything else in - nothing near this colour is drawn
        # anywhere else in the frame.
        #
        # A HUNDRED AND TWENTY, not two hundred, since the sweep of 23.09. The
        # two hundred was measured on the string as it read then, "JKX"; the
        # rename of 04.09 made it "DF3", three thinner letters, and the same
        # font draws 189 of those pixels (352 at a tolerance of thirty). The
        # lane was red from the rename on and nobody ran it. A document with no
        # text gives none, so the bar still separates the two answers it is for.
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
#
# The title's colour is what is checked rather than the panel's background: the
# background is translucent, so its value on screen depends on what is behind
# it, and the title is not. It is a colour NOTHING ELSE draws - see the note in
# rml/inspector.rml - because the front menu writes its own title in the blue
# this used to use, and two titles in one colour average to a point that is
# inside neither of them. Position is arithmetic again - the panel is 204 wide
# with right: 8px in a 640 space, so its left edge is at 428 and its right at
# 632, which is 802 to 1108 in the window. The title sits just inside that.
#
# The rule that puts it there is "body { width: 100%; height: 100% }". Without
# it the panel drew from x 0 to x 145, off the left edge of the frame, because
# right: 8px resolved against a containing block of no width - which reads as
# the 2D mapping being wrong rather than as a missing line of CSS.
#
# FORTY AND NOT A HUNDRED AND FIFTY, and the number came down for a reason that
# is worth reading before anybody puts it back.
#
# A glyph this small is mostly edge, and an edge is a blend between the title's
# colour and the panel behind it. That blend now happens in LINEAR light, where
# it used to happen on encoded values, so the run of pixels that are exactly the
# title's colour is shorter: what was over a hundred and fifty is sixty exact
# and seventy-five within four levels. Nothing about the panel, the document or
# the file interface changed.
#
# The tempting move was to widen the tolerance until the old number came back.
# It does come back - at thirty levels of slack there are 234 - and that is
# fitting the measurement to the number rather than the other way round: the
# count climbs smoothly with tolerance, because what is being counted is a
# gradient, so any number is reachable and none of them means anything.
#
# So the bar is set from what the frame actually holds, and the check keeps the
# question it was written for. That question is presence and POSITION - the
# check below it is the one that says top right - and forty is far above the
# nothing that a document which failed to load produces.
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
#
# One line, printed by the one place that changes a setting, so this covers the
# hit test, the listener, the row-to-cvar mapping and the cycle. It does NOT
# cover the routing above it - CL_MouseOwner, CL_RmlWantsMouse, the pointer the
# engine draws - because the click goes in through a console command that calls
# the same ProcessMouseButtonDown the real one does.
#
# THAT HALF IS COVERED IN THE SETTINGS LANE NOW, by inspector_point and
# in_pushmouse, which put a real event into SDL's queue and let it come back out
# the way a person's does. See the requires there. This lane keeps the cheap
# route on purpose: it clicks a great many rows, and each real one costs a frame
# of waiting for IN_ProcessEvents to drain the queue.
if [ "${DF3_SMOKE_RML:-0}" = "1" ]; then
    require 'inspector_click:'
    # r_showtris AND NOT r_shadowMap since the panel stopped being the settings
    # screen. A wireframe switch is what a debug panel is for; the shadow row is
    # on the settings screen, where the settings lane clicks it.
    require 'inspector: r_showtris 0 -> 1'
    # And again after the renderer was rebuilt, which is the same click on a
    # document that had to be built a second time.
    require 'inspector: r_showtris 1 -> 0'

    # AND THE CHEAT ROW MOVED. r_nocull is CVAR_CHEAT and this bench runs with
    # devMode 1, so a locked row here means the lock is reading the wrong
    # switch - which is exactly what it was doing, under the name sv_cheats
    # that this engine does not have.
    require 'inspector: r_nocull 0 -> 1'
    forbid 'r_nocull needs cheats'
fi

# The converted screen, drawn.
#
# The comparison this used to make - the same frame by both painters, differing
# only by the old cursor - is not available any more: one of the two painters
# has been deleted. See the note beside the walk above.
#
# THE SHADE, EXACTLY, is what is left and it is not nothing. The fill is asked
# for BY NAME rather than by "did anything draw", which is a tolerance of
# nothing at all: a channel dropped, a default substituted or a value parsed as
# something else all change it, and 51,51,153 is what the engine makes of the
# menu file's "backcolor 0.2 0.2 0.6". Where its centre of mass lands is the
# other half - a document that painted the whole window one colour would have
# the same pixels and a different centre.
#
# What went with the comparison, written down rather than quietly lost: a
# converter that gets a rectangle wrong by a pixel, or a colour wrong by a step
# in one channel, is no longer caught here. The converter's selftest checks its
# arithmetic; nothing checks its output against a reference picture any more,
# because there is no reference painter to make one.
if [ "${DF3_SMOKE_RMLMENU:-0}" = "1" ]; then
    require 'RmlUi: showing rml/mainMenu.rml'

    MENU_NEW="$RUN/home/$HOME_DATA_NAME/screenshots/df3_menu_new.tga"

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

    SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_icons.tga"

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

        # A FIELD, NOT A PICTURE. The checks above cannot tell the two apart:
        # a distance field sampled as an ordinary image still draws the icon,
        # smaller and with a hard edge, in the same box in the same colour. The
        # lane stayed green with df3DistanceField deleted from the material.
        #
        # What a picture cannot do is leave its surround alone. The sheet has no
        # alpha channel, so drawn as a picture the whole element is opaque and
        # paints over the blue the document puts behind this one icon; resolved
        # as a field, the surround is transparent and the blue shows through.
        close_box="$( doc_box $( doc_rect shape_close ) )"

        if [ -n "$close_box" ]; then
            python3 "$HERE/tga_colour_where.py" "$SHOT" "0,0,255@$close_box" --inside \
                || report "the shape sheet painted over its own background: it \
is being sampled as a picture rather than resolved as a distance field, which \
draws the right icon in the right place and the wrong way."
        fi

        # WHAT THE COLOUR CHECKS ABOVE ALSO SAY, and it is worth writing down
        # because it is not obvious: they are what proves a sprite RECTANGLE
        # names the right picture. The health and shield icons sit next to each
        # other in one sheet and are different colours, so a rectangle off by a
        # row answers with the other one and both checks fail.
        #
        # The shape sheet cannot make that claim about itself. Every icon in it
        # is the same colour once the style sheet has tinted it, and counting
        # ink does not separate them either - the X and the disc cover 1684 and
        # 1967 pixels, which is not a difference. A rectangle naming the wrong
        # shape icon would pass this lane, and the colour sheet is where the
        # packer's arithmetic is actually being checked.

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
    # Controls and Back. The count is the cheap half of "the screen was
    # assembled": a document whose list never got filled still shows, and still
    # draws its title.
    #
    # The number moves when a setting is added to cl_options.cpp or a row to the
    # document, and it is meant to: this lane failing on a new setting is the
    # lane noticing that the screen is built from the table rather than from a
    # copy of it. It moved DOWN by two the day normal and specular maps stopped
    # being settings at all.
    # It moved UP by six the day the six settings that had stopped needing a
    # vid_restart got rows: the shadow map's size, ambient occlusion, the render
    # scale, supersampling, the texture filter and anisotropy. Every one of them
    # had been live for a day and reachable only from a console.
    # And DOWN by one the day the settings screen and the console's debug panel
    # stopped being the same list: r_debugView left, because it is not a setting
    # - nobody chooses to play with the normal buffer on the screen.
    require 'RmlUi: showing rml/settings.rml, 23 row(s), 21 setting(s)'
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
    #
    # 426,145 is the centre of that row in Jedi Academy's menu and something
    # else in Jedi Outcast's - one binary, two games, two documents - so a
    # written-down coordinate is a check that passes in one lane and fails in
    # the other for no defect at all. It did.
    #
    # inspector_point prints what it aimed at and mouseowner prints where the
    # pointer ended up, and the claim is that they agree. That is the claim
    # either way, and it holds on any screen of any shape.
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
    #
    # RmlUi has no default style sheet, so an element nobody styled is INLINE,
    # and a column of divs written as if HTML rules applied lays out as a
    # paragraph of shrink-wrapped boxes. It looks almost right - one short box
    # per line reads as a row - and what gives it away is the width. Measured
    # before the base sheet existed: this row reported 175x18 inside a frame 480
    # wide, and its width changed when the value it displayed changed.
    #
    # A screenshot cannot see this and a person looking at the screen did not.
    # The number can: the row is asked how wide it is, and it has to fill the
    # frame it is in.
    ROW=$( grep -o 'inspector_click: opt_r_shadowMap at [0-9-]*,[0-9-]* [0-9]*x[0-9]*' \
        "$RUN/run.log" | head -1 | sed 's/.* \([0-9][0-9]*\)x[0-9]*$/\1/' )

    if [ -z "$ROW" ]; then
        report "the settings screen never said where its rows are"
    elif [ "$ROW" -lt 400 ]; then
        report "a settings row is $ROW units wide inside a frame of 480, which is a row \
shrink-wrapped around its own text rather than a row - the document is laying out \
inline, and the base style sheet is what says otherwise"
    fi

    MENU_BEFORE="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_before.tga"
    SET_A="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_a.tga"
    SET_B="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_b.tga"

    # ONE ROW CHANGED, AND ONLY ONE.
    #
    # The screen rewrites all twenty-one values every frame, so "the new value is
    # shown" is not the interesting half - a screen that rebuilt itself wrongly
    # would show it too. What has to hold is that nothing else moved, and a
    # centroid cannot say that: half a frame can change and still average out
    # to the middle of a box. --only-inside asks for every changed pixel.
    #
    # The box is the row, and the row says where it is: inspector_rect asked
    # the document, doc_box turned that into fractions of the frame. Written by
    # hand it would be right once and wrong the next time somebody moves a row -
    # and these screens are going to be redesigned.
    #
    # What is inside it is the VALUE, changing from off to on - about a hundred
    # and forty pixels of two short words. The row is already highlighted in
    # both frames, because the click that opened this screen left the pointer
    # where the row now is, and that is a better measurement than the one this
    # check started with: no hover fill to swamp the thing being measured.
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
    # menu is built from a file, so a row appearing or vanishing is a change to
    # an asset that nothing else in this run would notice. It was three while
    # the main screen was a stand-in with a Close row on it.
    #
    # And it differs per game now, because the two menus do: both have New game,
    # Load game, Settings and Quit, and Academy has a fifth for the character
    # screen. Outcast has no character customisation at all - its g_char_*
    # settings are not registered anywhere - so the row would be a door onto
    # four empty lists.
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

    SET_MAIN="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_main.tga"
    SET_BACK="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_back.tga"

    # BACK IS BACK, not out.
    #
    # The frame after the first escape has to be the MENU AGAIN, not merely
    # something other than the settings screen - a menu stack that threw
    # everything away in one step would also satisfy "not the settings screen",
    # and that is the commonest way one is wrong.
    #
    # THE CEILING IS THE CLAIM, and the floor is nothing.
    #
    # It used to ask for at least one differing pixel, on the reasoning that the
    # pointer does not move when a screen closes and so whichever menu row is
    # under it comes back highlighted. That stopped being true the day the
    # pointer and the keyboard began sharing a focus: the pointer is parked on
    # the title, which is not a row, and the two frames are now IDENTICAL - the
    # menu came back exactly as it was left, which is the better outcome and
    # which the old floor called a failure.
    #
    # A screen that closed everything instead of going back differs by seven
    # hundred thousand. That is what this measures.
    if [ ! -f "$SET_MAIN" ] || [ ! -f "$SET_BACK" ]; then
        report "the menu was not photographed on the way in and on the way out"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_MAIN" "$SET_BACK" \
            "$( doc_box $( doc_rect frame ) )" 0 25000 --only-inside; then
        report "escape from the settings screen did not land back on the menu it was \
opened from, or it landed there with more than the pointer's own row changed"
    fi

    # The keyboard moved to a different setting and changed that one. Named
    # rather than counted: "some setting changed" would pass a screen where
    # Enter re-fired the row the mouse had left focused, which is the mistake
    # this is here to catch.
    #
    # THE ROW IS TWO FURTHER DOWN THAN IT USED TO BE, and that is the shared
    # focus rather than a change of screen: the walk starts from the row the
    # mouse clicked now, instead of from nothing. Two presses from shadows lands
    # on the tone curve.
    require 'inspector: r_toneMap 0 -> 1'

    SET_C="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_c.tga"

    # And it moved DOWN ONE ROW, in the picture as well as in the log.
    #
    # The row the keyboard is on is drawn differently from the row the pointer
    # is on, deliberately - they are not the same fact - so this frame differs
    # from the one before it by the row the keyboard arrived at: its focus
    # highlight and its new value.
    #
    # AND BY THE ROW IT LEFT, which is the second box and is new. Clicking a row
    # moves the keyboard to it now - the pointer and the keyboard share one
    # focus, because two cursors on one screen is the defect and which of them
    # moved last is not a distinction anybody makes. So the row that was clicked
    # before this loses its highlight at the same moment. Without the second box
    # this reported seventeen thousand stray pixels on a screen behaving exactly
    # as designed.
    #
    # Both boxes come from the document rather than from a measurement of the
    # last frame that happened to contain them.
    if [ ! -f "$SET_C" ]; then
        report "the screen was not photographed after the keyboard used it"
    elif ! python3 "$HERE/tga_diff_where.py" "$SET_B" "$SET_C" \
            "$( doc_box $( doc_rect opt_r_toneMap ) )" 15000 0 --only-inside \
            --also-inside "$( doc_box $( doc_rect opt_r_shadowMap ) )"; then
        report "the keyboard did not move to the next row and change that row alone"
    fi

    SET_SCROLL="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_scroll.tga"

    # THE LIST CLIPS TO ITS BOX.
    #
    # Walking down past the bottom of the list scrolls it, and scrolling is the
    # first thing this interface has ever drawn that has to be CUT OFF. So
    # everything that changed has to be inside the list's own rectangle - which
    # the document is asked for rather than told.
    #
    # This is the check that found the scissor never worked. The rectangle
    # reached the renderer intact and was then only ever handed to Vulkan when
    # the DEPTH RANGE changed, so a clip set between two 2D draws was dropped:
    # measured, shrinking it by forty units on every side changed not one pixel
    # of the frame. Before the fix the rows above and below the box painted
    # nine and thirteen units past its edges.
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
    # load screen was reached from it by clicking a row. Both are statements
    # about routing: the first about cl_keys.cpp, the second about a screen
    # nobody has to name on the command line.
    # AND THE PAUSE SCREEN OFFERS WHAT THIS GAME HAS.
    #
    # One document, both games, and one row on it - Appearance - leads to a
    # screen only Outcast has so far. The client takes out any goto_ row whose
    # document is not there, so the SAME file offers six rows in one game and
    # five in the other, and the count is how that is read back.
    #
    # Both halves, because either alone passes on a broken rule: a client that
    # never pruned would give six everywhere, and one that pruned everything
    # would give five everywhere.
    # THE PAUSE SCREEN IS THE PROGRAM'S, and it is the same in both games:
    # resume, save, load, settings, and the two different ways out. Nothing on
    # it is about the person in the world any more.
    require 'RmlUi: showing rml/ingame.rml, 6 row(s)'

    if [ "$GAME_ID" = "jo" ]; then

        # THE SCREEN ITSELF, and it was reached by clicking the row.
        require 'inspector_rect: blade_0 at'
        require 'inspector_rect: blade_5 at'
        require 'inspector_rect: preview at'

        # A COLOUR CHOSEN REACHED THE GAME, not just the screen.
        #
        # Read from the GAME MODULE's own line rather than by printing the
        # cvar. The game watches that cvar and repaints the blade in the
        # player's hand out in the world when it moves, and this line is what
        # it says when it does - so what is checked is the whole path, from a
        # row in a document to a blade in a hand, rather than a string being
        # written somewhere.
        require 'saber: the blade turned orange (1)'

        # AND THE PREVIEW TURNED COLOUR IN THE SAME BREATH.
        #
        # Frames rather than the cvar, because the cvar is already read back
        # above and the claim here is different: the blade a person is looking
        # at while they choose is the blade they are choosing. A screen that
        # wrote the setting and applied it on the way out would pass the line
        # above and fail this.
        #
        # CROPPED to the preview rather than asked to hold the difference
        # inside it. The row that was clicked lights up too, and that is a
        # change as real as the blade - so "everything that changed is in the
        # preview" is false on a screen that works, and was, and cost a run to
        # notice. What is wanted is "the preview changed", which is a count
        # inside a crop.
        APP_BEFORE="$RUN/home/$HOME_DATA_NAME/screenshots/df3_app_before.tga"
        APP_AFTER="$RUN/home/$HOME_DATA_NAME/screenshots/df3_app_after.tga"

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
    #
    # An instant close and a finished fade produce the SAME picture - the screen
    # is gone in both - so the only difference is how long the document went on
    # existing, and the engine says. The floor is most of the duration rather
    # than all of it because the close happens on the first frame past the
    # deadline and a frame is not free.
    #
    # rml/main.rml is the screen this measures because it is the one the lane
    # leaves by name, at 1600 milliseconds, before turning the fade off.
    #
    # The LONGEST of them rather than the first, and the difference is not
    # bookkeeping. This document is opened and closed several times in the lane
    # and only one of those closes is the one with the fade turned up; the
    # others belong to checks that turn it off precisely so they do not spend
    # three seconds each. Reading the first close therefore measured whichever
    # check happened to be written earliest in the config, which is a fact
    # about the file and not about the engine. The longest is the claim being
    # made - that a close CAN be held open for the whole fade - and a close
    # that destroys the document on the spot still fails it, because then every
    # number is small.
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
    #
    # The lit track is a colour nothing else on this screen paints, so its
    # presence is the state. BOTH FRAMES, because one alone proves nothing: a
    # switch permanently lit passes "on" and a switch that never lights passes
    # "off", and only the pair says the shape follows the value.
    #
    # df3_set_a is taken with r_shadowMap at 0 and df3_set_b after the row was
    # clicked, which is the same pair the row-change check above uses.
    # COUNTED, not looked for. Other settings on this screen are on by default
    # and their switches are lit in both frames - measured, 522 pixels of one -
    # so "is the colour present" is answered yes before anything is clicked.
    #
    # What says the shape follows the value is the DIFFERENCE: exactly one more
    # switch is lit after the row was clicked. A switch permanently lit gives
    # zero, one that never lights gives zero, and one that lit every row would
    # give thousands.
    # tone_ui, because the track is a colour on a DOCUMENT: the interface is
    # drawn after the tone curve and before the sRGB encode, so the encode is
    # the only thing between what the stylesheet says and what the file holds.
    # 29,92,138 arrives as 95,162,194, and at that colour the counts are 960
    # and 1482 - a difference of 522, which is the "about 520" the note above
    # was written from. At the stylesheet's own numbers both counts are zero and
    # the difference is zero, which reads exactly like a switch that never
    # lights.
    SW_TRACK="$( tone_ui 29,92,138 )"
    SW_A=$(python3 "$HERE/tga_count_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_a.tga" "$SW_TRACK")
    SW_B=$(python3 "$HERE/tga_count_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_b.tga" "$SW_TRACK")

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
    #
    # Both arrows are the same glyph in the same font on the same row. At the
    # first value the left one is dim and the right one is not, and the gap
    # between them is the claim.
    #
    # --peak, not the mean, and that distinction cost a run. A 16x16 box holding
    # an arrow is mostly the background behind it, so the two boxes averaged
    # 14.7 and 12.1 while the arrows in them were 130 and 45. The mean answers a
    # question about the box; the peak answers the one about the thing in it.
    ENDS_L=$( doc_rect less_r_shadowMapPCF )
    ENDS_R=$( doc_rect more_r_shadowMapPCF )

    if [ -z "$ENDS_L" ] || [ -z "$ENDS_R" ]; then
        report "the stepper's arrows did not report their boxes, so nothing was \
measured about the one at the end of the list being drawn dead"
    else
        if ! python3 "$HERE/tga_box_delta.py" \
                "$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_ends.tga" \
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

    # AND THE RENDERER SURVIVED THE SECOND OF THEM. The shadow map is destroyed
    # and rebuilt between two frames when that number changes; the line is the
    # renderer saying it did the rebuild, and the run reaching the end is the
    # rest of the claim.
    #
    # The size on the line is the ATLAS and not the setting: three tiles across
    # and two down PER LIGHT, and the atlas holds two, so a tile of 512 is an
    # image of 1536 by 2048. Worth having in the check rather than a substring
    # of it - the number a player picks and the image the device is asked for
    # differ by a factor of three in one direction and four in the other, and a
    # line that said 512 would be the renderer describing something it did not
    # make.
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
    #
    # This is a check against a SILENT ZERO, which is the failure mode of every
    # effect declared in a style sheet: RmlUi parses an animation it cannot run,
    # says nothing, and the frame looks like a frame. The opacity is read out of
    # the live document twice - five frames after the screen was asked for, and
    # again once it has settled - and the two have to differ.
    #
    # The settled one has to be exactly 1. A fade that ended early, or an
    # animation with the wrong fill, leaves a screen permanently dimmer than it
    # should be, and nothing else here would notice.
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
    #
    # One answer proves nothing: an owner that never takes the mouse says "the
    # game has it" every time, and one that never gives it back says "a document
    # has it" every time, and both of those pass any single check. Three
    # different answers out of three questions is the claim.
    #
    # WHERE each is asked matters, and getting that wrong is how this check was
    # written the first time. The question in the settings config is in the
    # front end, where there is always a screen up and therefore always a
    # document holding the pointer. The only place the game can have it is in a
    # map with nothing on top, which is the last thing the load-screen config
    # does.
    #
    # THERE WERE THREE ANSWERS AND THERE ARE TWO. The third was "the old
    # interface has it" - the state at the front end after the new menu was
    # closed, when the old one took the pointer back - and it went with that
    # interface. Two different answers out of two questions is still the claim;
    # what is lost is the hand-over between two interfaces, which cannot happen
    # any more.
    #
    # This is the check for the report that the mouse dies after the new menu is
    # opened and closed. It is not the whole of that report: whether the DEVICE
    # is grabbed is decided in IN_Frame, out of window focus and full screen,
    # and a headless run has neither. What this pins is the half that lives in
    # the client, which is also the half that was written in two places.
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
    #
    # The old interface has paused for "ingame" and "datapad" since 2002 and the
    # new one never did: opening the pause menu did not pause, so a person
    # reading their objectives could be killed while reading them. It got worse
    # the morning a screen learned to say it covers the window, because then the
    # world was not drawn either - running, invisible, behind an opaque menu.
    #
    # BOTH LINES, because either alone passes on a broken client: one that never
    # pauses gives the second without the first, and one that never lets go
    # gives the first without the second.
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
        NEWSAVE="$RUN/home/$HOME_DATA_NAME/saves/$SLOT.sav"

        if [ ! -s "$NEWSAVE" ]; then
            report "the save screen did not write $NEWSAVE - the second New save \
went somewhere else, or over the first"
        elif [ "$( stat -c %s "$NEWSAVE" )" -lt 4096 ]; then
            report "the save screen wrote $( stat -c %s "$NEWSAVE" ) bytes to $SLOT, \
too small to hold a level"
        fi
    done

    SET_D="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_d.tga"

    # The menu was left by keyboard. The frame after it has to be the frame from
    # before any screen was ever shown, but for ONE THING - see below.
    # Enter opened the row the keyboard was on, and the row named a document.
    # Without this the two escapes below could be leaving a menu that Enter had
    # never left at all.
    require 'RmlUi: showing rml/load.rml'

    # THE ONE THING IS THE CURSOR, and it is not a defect: the keyboard walked
    # down to the third row before it pressed Enter, and coming back out of a
    # screen puts you where you were rather than at the top. So the frame after
    # differs from the frame before by exactly one highlighted row.
    #
    # This check used to demand the two frames be identical, and it passed for a
    # reason that has stopped being true: the frame BEFORE was drawn by the old
    # interface, which was what stood at the front end until a document was
    # named, and it kept no such state. Both frames are the same interface now
    # and it remembers.
    #
    # So the claim is sharpened rather than weakened: the difference has to be
    # INSIDE the row band and nowhere else. A settings screen that failed to
    # tear down, a document left at half opacity, a menu that came back with its
    # list unbuilt - all of those put changed pixels outside that band, and
    # --only-inside is what says "everything that changed is here" rather than
    # "the average of what changed is here".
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

    SET_MODEL="$RUN/home/$HOME_DATA_NAME/screenshots/df3_set_model.tga"

    # A SCENE INSIDE THE DOCUMENT'S OWN BOX.
    #
    # <model> is the one element the interface library does not draw. It takes
    # part in layout like any other box, and then the client reads that box back
    # and submits a refdef into it - so the two halves that can disagree are
    # WHERE the document put the element and WHERE the scene was rendered, and
    # this check is exactly that comparison: the fixture's model is cyan, and
    # nothing else in the interface is, so the centroid of the cyan is where the
    # scene landed. The box comes from the document, not from a measurement, so
    # moving the element in the RML moves the check with it.
    #
    # EVERY cyan pixel, not the average of them, and the box is the element
    # SHRUNK by thirty units a side rather than the element itself. Both halves
    # are measured rather than chosen: the fixture's model covers 76 by 63
    # pixels of a box that is 360 by 300, so it can slide a long way inside its
    # own element without leaving it. Moving the viewport two hundred pixels to
    # the right - a scene rendered where the element is not - left the centroid
    # inside the full box AND left every pixel inside it, and the check stayed
    # green through both. Shrunk, the same mutation runs 47 pixels past the
    # right edge and says so.
    #
    # What this cost, and what it is really guarding: every measurement of the
    # first attempt was CORRECT - right shader, right viewport, right
    # projection, real indexed draws - and the frame was empty, because the
    # fixture's models are flat quads authored facing their own -X and the
    # element's angle left them facing away. A model that is drawn, culled and
    # invisible looks exactly like a model that was never submitted. So the
    # count is part of the assertion, not decoration: a picture of nothing is
    # what a backfacing model produces, and it is also what a broken viewport
    # produces, and the log cannot tell them apart.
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
    #
    # Three boxes, three colours, one picture. The model bakes blue into its own
    # surface, its default skin paints green and its alternate skin red, so the
    # three elements answer four questions between them: nothing means the
    # skeleton never reached the scene, blue where green belongs means the skin
    # was ignored, red where green belongs means the wrong one was applied, and
    # green where blue belongs means an element wore its neighbour's skin.
    #
    # Each colour has to be INSIDE its own element's box, and the box comes from
    # the document rather than from a measurement - the same rule the plain
    # model above is held to, and for the same reason: a scene rendered into the
    # wrong viewport is a picture of the right thing in the wrong place, and a
    # count alone cannot see it.
    # THE SCREEN ITSELF: the lists came from the disk, and picking a row
    # changed both the setting and the picture.
    # THE CHARACTER SCREEN IS ACADEMY'S. Outcast has no character to choose -
    # its half is the appearance screen, checked further down - and the block
    # that drives this one is gated the same way in the config.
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

    CHAR_A="$RUN/home/$HOME_DATA_NAME/screenshots/df3_char_a.tga"
    CHAR_B="$RUN/home/$HOME_DATA_NAME/screenshots/df3_char_b.tga"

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
        #
        # The lists used to draw the icon beside each row, and the fixture's
        # icons are a colour nothing else in the frame is - so counting that
        # colour counted icons. They are gone on purpose: a number reads,
        # speaks and translates, and the pictures were four hundred pixels of
        # screen saying less than the word beside them. The count is kept and
        # turned round, because "we stopped drawing them" is a claim like any
        # other and a screen that quietly went back to drawing them is a screen
        # nobody meant.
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

    # AND THE ANIMATION, THREE WAYS, WITH ONE MODEL AND THREE CLICKS.
    #
    # A hit says which frames, a miss says which name. Neither line is worth
    # anything alone: a client that resolved nothing would still print the miss
    # for every move, and one that never reported would pass a check written
    # only for the hit. The fixture's animation.cfg was given BOTH_FORCEJUMP1
    # and BOTH_ROLL_F and deliberately not BOTH_FLIP_F, so the three come out
    # of the same walk down the same list.
    #
    # The model is the PLAYER'S - g_char_model, which this fixture leaves at
    # df3 - and not df3char, which is the species the character screen above
    # offers. Nothing on that screen was clicked to change it, and that is the
    # point of naming it here: the moves preview shows whoever the player
    # currently is, not whoever the last screen was looking at.
    require 'model: models/players/df3/model.glm does BOTH_FORCEJUMP1, frames 0..2'

    require 'moves: group 0 "@MENUS_ACROBATICS", 12 move(s), showing 1'
    require 'model: models/players/df3/model.glm has no animation called BOTH_FLIP_F'

    require 'moves: group 0 "@MENUS_ACROBATICS", 12 move(s), showing 2'
    require 'model: models/players/df3/model.glm does BOTH_ROLL_F, frames 0..2'

    # THE SECOND GROUP, WITH THE CURSOR BACK AT THE TOP. Showing nought is the
    # check: the click before this one left it at two, and two is not a move
    # every group has - a cursor carried across would ask this group for a row
    # that is not there.
    require 'moves: group 1 "@MENUS_SINGLE_FAST", 7 move(s), showing 0'
    require 'inspector_text: move_desc says "@MENUS_STAB_BACK_DESC"'

    fi

    # THE LIST FROM THE DISK, and the two directories that are not on it.
    #
    # df3char has everything and is offered with two heads and one of each other
    # part - the counts matter, because a reader that stopped at the first skin
    # of each kind would produce the same list of species.
    #
    # df3noicon has a torso skin with no icon beside it and df3nochoice has no
    # PlayerChoice.txt; neither may appear, and "forbid" is the only way to say
    # that. Both were built by the same loop as the one that passes, so what
    # separates them is exactly the rule being checked.
    # TWO TORSOS AND ONE OUTFIT, which is the whole of the pairing rule on one
    # line. torso_z1 is offered as a torso - it is a skin with an icon like any
    # other - and there are no lower_z trousers, so it is not offered as
    # something to WEAR. A rule that paired by position rather than by letter
    # would make two outfits here and dress somebody in half a costume.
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

    G2_SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_g2.tga"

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
            #
            # The distance the scene is rendered from comes from the bounds the
            # document states; get them wrong and the model is not misplaced, it
            # is the wrong size. Measured both ways on this fixture: 41850
            # pixels with the model's own box and about 7800 with the man-sized
            # default that applies when the attribute is ignored. Twenty
            # thousand sits between them, and it is also about a fifth of what
            # the element covers - so this is "the model fills its box", not a
            # number copied off one run.
            if ! python3 "$HERE/tga_has_colour.py" "$G2_SHOT" "$G2_COLOUR:20000"; then
                report "$G2_ID drew too few pixels of $G2_WHAT to fill its \
element - the scene is being rendered from a distance worked out for a \
different sized model"
            fi
        done
    fi

    # TURNED BY DRAGGING, and only the one that was dragged.
    #
    # The dragged model is a flat quad turned sixty degrees, so what the camera
    # sees of it narrows to about half - measured, 41850 pixels before and
    # 22373 after. A RANGE rather than a threshold, because both ends are real
    # failures: too many pixels is a drag that did nothing, and too few is a
    # model that stopped being drawn, which at ninety degrees would look
    # exactly like success.
    #
    # And its two neighbours are the control. They are the same model in the
    # same document and they are NOT draggable, so a drag that turned the
    # camera, the scene or every preview at once would move them too. Measured
    # at 41850 each, before and after, to the pixel.
    G2_TURN="$RUN/home/$HOME_DATA_NAME/screenshots/df3_g2turn.tga"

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
    #
    # Three of these four elements draw the SAME hilt model, so nothing about
    # the model separates them. What separates them is the colour attribute on
    # two of them and one line in a .sab file on the third, which is exactly the
    # pair of claims worth making: a blade whose colour came from a constant
    # would paint the second one green, and a reader that treated noBlade as
    # decoration would light the third.
    # THE DEAD DOOR IS GONE AND THE LIVE ONE IS NOT. Both halves, because
    # either alone passes on a broken rule: a client that never pruned keeps
    # both, and one that pruned everything keeps neither.
    require 'inspector_rect: goto_settings at'
    require 'inspector_rect: no element "goto_nowhere"'
    require 'RmlUi: goto_nowhere leads to rml/nowhere.rml, which is not there'

    require 'inspector_rect: sab_green at'
    require 'inspector_rect: sab_red at'
    require 'inspector_rect: sab_dark at'
    require 'inspector_rect: sab_held at'

    # AND IT IS DRAWN OFF THE MUZZLE TAG, which is the Outcast path.
    #
    # The fixture hilt has a *flash and no *blade1, which is every hilt that
    # game ships: the *blade convention arrived with Academy. So the reader
    # falls back, and the blades below are proof that the fallback places them -
    # the earlier version of this fell back to "bolt zero" of an empty list,
    # got the identity matrix, and drew every blade at the middle of its
    # element whatever model it belonged to.
    forbid 'so this hilt has no blade'

    SAB_SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_saber.tga"

    if [ ! -f "$SAB_SHOT" ]; then
        report "the sabre document was not photographed"
    else
        # tone AND NOT tone_ui, and the difference is which pipeline the thing
        # is in rather than where it appears. A blade in one of these elements
        # is geometry in a scene the renderer draws, so it meets the exposure
        # and the curve like any other surface; the panel it sits on is a
        # document and meets only the encode. Measured in the frame: the blades
        # are 0,232,0 - 232,0,0 - 232,0,232, which is tone() of each, while the
        # switch track two checks up is tone_ui() of its stylesheet colour.
        #
        # The other three-dimensional elements in this lane were converted
        # already and read 0,232,232 and 0,232,0; these four were missed because
        # they are written as literals rather than through the helper.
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
        #
        # Being inside the element proves almost nothing here: an unattached
        # hilt sits at the entity's own origin, which is the centre of the
        # element, and that is inside it too. So the box asked about is the top
        # two fifths of the element - where a raised hand is and where the
        # centre is not. That is the whole of UI-58 in one measurement: a second
        # skeleton was loaded, attached to a bolt of the first, and its blade
        # followed the bone.
        #
        # Measured both ways on this fixture. Attached, the blade centres at
        # 0.12 of the way down its element; unattached it centred at 0.50, and
        # every element in the picture reported the same origin.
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
#
# The same turn twice - cg_turnAnims off, then on - so the measurement is the
# PAIR. Neither half means anything alone: the model is animated, the camera
# follows the yaw, and any single frame differs from any other for reasons that
# have nothing to do with the feature.
#
# Two claims, in opposite directions:
#
#   before the turn starts the two runs agree, because a switch that changes a
#   standing character has changed something other than turning;
#
#   during the turn they do not, in at least three of the five frames.
#   Measured with the hips animation alone: 369 pixels before the turn, then
#   10327, 11637, 2692, 10368, 12981. The small one is real and is why the
#   claim is "three of five" rather than "all" - the animation loops, and one
#   shot catches it back near the pose it started from. With the feet trailing
#   as well the same numbers are 29188 to 79846.
#
# The whole frame rather than a box on the man, and that is not laziness: once
# his feet stop following the view he leaves the place a box would have been
# drawn around, which is the entire point of the change. A centroid inside a
# box would fail for the reason the lane exists.
#
# WHAT THIS DOES NOT SAY is that turning looks right. It cannot: the fixture's
# character is a flat quad rigid to one bone, so the half of the change that
# keeps the TORSO facing the view - the spine bending by the difference - has
# nothing to bend and nothing to show. What the lane sees is the other half,
# that the feet stopped following, and that is exactly what it claims.
if [ "${DF3_SMOKE_TURN:-0}" = "1" ]; then
    TURN_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"

    # FOUR THOUSAND, and the number is measured rather than chosen.
    #
    # It was one thousand, set at the value a quiet machine produced, and a full
    # run of seventy lanes failed it at 1126 - a thirteen per cent miss on a
    # control that was not measuring what it was over by.
    #
    # What the residual IS: the two standing shots are taken at different
    # moments, setviewpos resets the camera exactly (see the note in the prepass
    # block) but nothing resets the animation clock, so the character is at a
    # different point of his idle. How far apart that leaves him depends on the
    # sequence of frame durations, which depends on what else the machine is
    # doing. Measured on the same binary: 4 pixels running alone, 369 and 1126
    # under a full run.
    #
    # Why four thousand is still a check and not a shrug: the TURNING
    # differences this lane also measures start at 29188. A ceiling of four
    # thousand leaves a factor of seven between the loudest standing frame ever
    # seen and the quietest turning one, and anything that actually changed the
    # standing pose would land in that gap rather than under it.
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
    #
    # The two are worth separating because they fail separately: the hips
    # animation reaching the bone moves the silhouette by about thirty pixels,
    # and the feet staying put while the camera swings past moves it by nearly
    # three hundred.
    #
    # EVERY FRAME OF THE TURN, and the largest of them, rather than the last
    # one. Written against the last frame this was green here and red in CI on
    # the same commit, for a reason that is a property of the fixture and not
    # of the change: its character is a flat quad, so at some angle it is
    # exactly edge-on and has NO pixels at all. Which frame that lands on
    # depends on how fast the machine was going. Asking for the biggest
    # displacement across the turn cannot fall into that hole - the model is
    # missing from one frame, not from all of them.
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
        require 'material maps found beside an albedo: 0 normal'
    else
        FOUND=$( grep -o 'material maps found beside an albedo: [0-9]* normal' \
                 "$RUN/run.log" | grep -o '[0-9]*' | sort -rn | head -1 )
        if [ -z "$FOUND" ] || [ "$FOUND" -lt 1 ]; then
            report "the renderer found no normal map beside any albedo, and one is sitting next to df3_sfx.tga"
        fi
    fi
fi

# THE SKY WE SHIP, under the name the game uses, drawn and moving.
#
# Two claims and they are independent. The first says OUR definition was the one
# in force: the cloud picture is loaded, and nothing but our material names it,
# so it could only have got there through a material found under the retail
# name textures/skies/kejim. The second says the layer is doing its job.
#
# The retail box the material names is not here, so the box does not draw and
# everything in the frame that is not the room is the layer.
if [ "${DF3_SMOKE_SHIPSKY:-0}" = "1" ]; then
    require 'textures/df3/clouds_kejim'

    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"
    if [ ! -f "$SHOT_DIR/df3_shipsky_a.tga" ] || [ ! -f "$SHOT_DIR/df3_shipsky_b.tga" ] \
            || [ ! -f "$SHOT_DIR/df3_shipsky_c.tga" ]; then
        report "the shipped sky was not photographed three times, so nothing here was checked"
    # --threshold 1, and the default threshold is why this check was wrong the
    # first time it ran.
    #
    # It reported that nothing had moved, and the two files had different
    # checksums: the layer had moved and every pixel it touched had changed by
    # one or two levels, which is under the eight a pixel normally has to differ
    # by before it counts. That default is right for the checks it was written
    # for - a crosshair appearing, a model drawn - and wrong for this one, where
    # the whole point is a pale layer drifting slowly over a sky. Ten times the
    # speed still reported zero, which is what said the threshold was the
    # problem rather than the material.
    #
    # The box is the upper part of the frame, where the sky is and the room is
    # not, and it is where the CENTRE of what changed has to be rather than all
    # of it: at a threshold of one, a scattering of pixels anywhere in the frame
    # differs by a level for reasons that have nothing to do with the sky.
    #
    # Either gap will do. A layer that is not drawn at all fails both; a layer
    # whose period happens to divide one of the two gaps fails that one and
    # passes the other, which is the difference between a defect and a
    # coincidence and is why there are two.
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
#
# The fixture's six sky faces are six colours nothing else here uses, so a wall
# wearing one of them is a wall that was shaded out of the cube. Looking along
# +Y is "bk", green - measured, not assumed: DrawSkyBox indexes the images
# through sky_texorder = { 0, 2, 1, 3, 4, 5 }, which swaps the second and third,
# and the sky checks in this file already stand on that.
#
# The stillness half is the point of the whole key. What it replaces is one
# picture at two scales creeping at 0.0195 and 0.05, so a frame taken ninety-
# seven frames later is a different frame. Here it has to be the same one.
# --threshold 1 for the same reason the sky check needs it: a drift of one or
# two levels is exactly what a slow scroll looks like, and the default of eight
# would let it through.
if [ "${DF3_SMOKE_BACKDROP:-0}" = "1" ]; then
    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"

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
    #
    # "The wall is the wrong colour" has two causes and they need different
    # work: the surface never reached RB_StageIteratorBackdrop, or it reached it
    # and drew the wrong thing. This lane spent three runs on the first while
    # reasoning about the second. The renderer says which, once per shader per
    # map, and the line carries the vertex count because nought vertexes is a
    # third answer again - the surface came out of the static VBO, where there
    # is nothing per-frame to write a direction into.
    require 'backdrop textures/df3/backdrop: '
    forbid 'backdrop textures/df3/backdrop: 0 vertex'

    if [ ! -f "$SHOT_DIR/df3_bd_a.tga" ] || [ ! -f "$SHOT_DIR/df3_bd_b.tga" ]; then
        report "the backdrop was not photographed twice, so nothing here was checked"
    else
        # THE COLOUR IS NOT WRITTEN DOWN HERE, and the first version of this
        # check wrote it down and was wrong for it.
        #
        # The fixture paints the "bk" face rgb(0,153,0). What arrives on screen
        # is rgb(0,176,0) - the same green after the renderer's colour space -
        # so an exact match against the source colour reported "absent" while
        # the wall was showing exactly the right face. Measured, in this lane's
        # own first run.
        #
        # So it compares the wall against THE SKY IN THE SAME RUN instead. Both
        # are the bk face seen along +Y, one drawn by the sky path and one by
        # the backdrop path, and what has to hold is that they agree. That
        # survives a tone curve, a colour space and the next one - and it says
        # something stronger than a literal ever could: the new path and the old
        # path answer "what colour is this direction" the same way.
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
    OSHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_override.tga"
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

        # THE RULE, asserted rather than only printed. A loose file beats one
        # inside an archive whatever either is called, and between two loose
        # files the one whose name sorts LATER wins. Both halves matter to us -
        # the first says our override reaches a retail install at all, the
        # second says what to call it so a player's mod does not quietly take it
        # back.
        #
        # THE SECOND HALF USED TO SAY EARLIER, and that is worth writing down
        # rather than quietly editing. It was measured, twice, and it was true
        # of the machine it was measured on: FS_ListFilteredFiles handed back
        # whatever order the file system gave it, ScanAndLoadShaderFiles
        # reverses that and takes the first match, so the winner was whichever
        # file the directory happened to yield last. A full sweep on other
        # hardware reported the opposite and it was recorded as a flake.
        #
        # It was not a flake, it was the rule having no author. Each search path
        # sorts its own files by name now - FS_SortFileList - so between two
        # loose files in one directory the later NAME wins, on every machine.
        # That is the convention every Quake mod has been written against for
        # twenty-five years: a mod called zz_ beats what shipped. Ours are df3_,
        # which loses to a mod somebody deliberately named to win.
        #
        # THE FIRST HALF IS NOT DECIDED BY THE ALPHABET AT ALL, and the "early"
        # case is what proves it: a loose file called aa_ still beats a material
        # inside a pk3. That is the order of the search paths, which is authored
        # - a mod directory, a numbered archive, then the game directory itself
        # - and the sort deliberately does not reach across it. A first attempt
        # sorted the whole list at once, and this case caught it: the pk3 won,
        # and an override in base/shaders would have stopped reaching a retail
        # install depending on what it was called.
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
#
# Two claims, and each fails on its own kind of nothing:
#
#   the layer is THERE - counted by its own colour, which is on none of the six
#   faces of the box behind it, so this says the LAYER drew rather than that the
#   sky did. With a sky shader that has no stages, which is what this fixture
#   had until now and what all twenty-three of Jedi Outcast's have, the count is
#   zero;
#
#   and it MOVED between two frames two seconds of game time apart. A layer
#   drawn once and left alone answers the first claim perfectly.
#
# The change is measured over the sky wall and nowhere else - the room's floor
# and walls are in frame too and they are not supposed to move.
if [ "${DF3_SMOKE_SKYCLOUDS:-0}" = "1" ]; then
    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"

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

        # AND IT IS A LAYER, not a repaint. The face behind it is still in the
        # frame - measured at 173564 pixels of the box's green beside 262629 of
        # the layer's orange - which is what "half transparent" has to mean and
        # what an opaque cloud texture would quietly take away. Every other sky
        # check in this bench reads the marks on those faces.
        # THE SKY, AND IT DECODES NOW - tone_tex, not tone.
        #
        # This comment used to say the opposite, and the sentence it used to say
        # is the whole of why PBR-41 existed: the six faces are baked into a
        # cubemap, R_CreateSkyCubemap had to name the format out loud because a
        # cubemap is created empty, and what it named was UNORM. So 153 in the
        # file was 0.6 of light where the same byte in any other texture is
        # 0.318, and the sky alone was graded differently from everything in
        # front of it. tr_sky.cpp says _SRGB now and the sky is an ordinary
        # texture again, so this reads through tone_tex like every other check
        # that names a byte out of a file.
        #
        # WHAT THAT MOVED, measured on one machine either side of the one-word
        # change, four sky faces by dominant colour:
        #
        #   green face   rgb(0,208,0)   -> rgb(0,176,0)
        #   red face     rgb(224,0,0)   -> rgb(208,0,0)
        #   blue face    rgb(0,144,232) -> rgb(0,40,232)
        #   yellow face  rgb(232,224,0) -> rgb(232,208,0)
        #
        # The blue face is the one worth reading. Its green channel is 144 in
        # the file - a mid tone, which is where an sRGB encode and a linear read
        # disagree most - and it fell to 40. The saturated channels barely move
        # because a curve pins both ends. That is the shape of "this texture was
        # never decoded", and no check in this bench saw it: the sky-face checks
        # ask for dominance and distinctness on purpose, so that they survive a
        # tone curve, and they survived this too.
        #
        # AND THIS CHECK SAW NOTHING EITHER, for a worse reason. It was written
        # as a backslash continuation followed by these comment lines, and that
        # is not a continuation: the backslash splices the newline away, the
        # comment eats the rest of the spliced line, and the command ran with no
        # arguments at all. Bash then took the next line as its own command and
        # tried to EXECUTE the .tga. The if-list ended on that failure, so the
        # condition was false, so report was never called - a check that has
        # never run, in a lane that has been green for weeks. Comments go above
        # the command now, which is the only shape that cannot do this, and
        # tools/ci/check_lanes.py fails the build on the shape itself.
        if ! python3 "$HERE/tga_has_colour.py" \
                "$SHOT_DIR/df3_clouds_a.tga" "$( tone_tex 0,153,0 ):20000"; then
            report "the sky box is not visible behind the cloud layer, so the layer is covering it rather than sitting on it"
        fi
    fi
fi

# WHAT THIS BUILD SHIPS, AND WHETHER IT ARRIVED - the report, not the manifest.
#
# The check is that the engine NAMES the missing files. "Something is missing"
# is not worth printing: the whole failure this replaces was a person who had no
# idea anything was missing, and a message that does not say what would have
# left him exactly where he was.
#
# So both entries are demanded by name. rml/main.rml and the cloud texture are
# two different things that arrive by two different routes - a document and a
# picture - and an install can perfectly well have one and not the other.
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    require "missing  rml/main.rml"
    require "missing  shaders/df3_skies.shader"
    require "missing  textures/df3/clouds_kejim.png"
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
#
# Two claims, and the second is the one this lane was written to make.
#
# First: the bench draws a curved surface at all. Until today every fixture
# surface was planar, so tr_curve.cpp and the SF_GRID path had never executed -
# and a lane about patch tessellation running on a map with no patches would
# pass on an absence. The engine says how many patch surfaces the map has, so a
# map that has none says zero and this fails.
#
# Second: the setting changes the geometry. The same map loaded at
# r_subdivisions 16 and at 1 has to come out with a different number of
# vertices, and more of them at 1 - the setting is the error a curve is allowed,
# so less error means more subdivision. Which way round matters: a lane
# demanding only "different" would pass on a setting wired backwards.
if [ "${DF3_SMOKE_PATCH:-0}" = "1" ]; then
    # The map's own count when it loaded, and then the retessellation's. Two
    # different lines because they are two different events, and the second is
    # the one that must exist: it is printed only by R_ReTessellateWorld, so a
    # build that went back to needing a map reload has no second line at all.
    PATCH_COARSE=$(sed -n 's/.*world patches: [1-9][0-9]* surface(s), \([0-9][0-9]*\) vertex(es).*/\1/p' \
        "$RUN/run.log" | head -1)
    # THE RETESSELLATION AT r_subdivisions 1, named by the value in the line
    # rather than by its position among the lines.
    #
    # The config sets the setting back to 4 when it is done, which is another
    # retessellation and another line, so "the last one" is the restore. Taken
    # that way the lane read 18 vertices - which is what 4 produces - and would
    # have gone on doing so however the setting behaved at 1.
    PATCH_FINE=$(sed -n 's/.*retessellated [0-9]* surface(s), [0-9]* vertex(es) -> \([0-9][0-9]*\) at r_subdivisions 1$/\1/p' \
        "$RUN/run.log" | head -1)

    if [ -z "$PATCH_COARSE" ]; then
        report "no map with a curved surface in it was loaded, so nothing here was measured"
    elif [ -z "$PATCH_FINE" ]; then
        report "r_subdivisions changed and the world was not tessellated again - the setting still needs the map reloading"
    else
        echo "  patch vertices: $PATCH_COARSE at r_subdivisions 16, $PATCH_FINE at 1"

        if [ "$PATCH_COARSE" -lt 4 ]; then
            report "the map's patch turned into $PATCH_COARSE vertices, so nothing curved was built at all"
        fi

        if [ "$PATCH_FINE" -le "$PATCH_COARSE" ]; then
            report "r_subdivisions 1 gave $PATCH_FINE vertices and 16 gave $PATCH_COARSE - a smaller allowed error has to give MORE geometry, so the setting is not reaching the tessellation"
        fi
    fi

    # And it reached the screen. A count that rises while nothing is drawn is a
    # count of geometry nobody sees.
    for SHOT in df3_patch_coarse df3_patch_fine; do
        if [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/$SHOT.tga" ]; then
            python3 "$HERE/tga_is_a_picture.py" \
                "$RUN/home/$HOME_DATA_NAME/screenshots/$SHOT.tga" 2 \
                || report "$SHOT is one flat colour, so the curved surface is not in the frame"
        else
            report "$SHOT was not taken"
        fi
    done
fi

# THE CRACK BETWEEN TWO PATCHES, CLOSED - and the number that says it was.
#
# R_StitchAllPatches reports what it did on every map now, so this reads the
# engine's own count rather than a picture. A picture cannot tell a closed seam
# from a seam that was never open: both are a wall.
#
# The number has to be ABOVE ZERO and it has to belong to this map, which is why
# the map's name is in the pattern. df3_room2 is loaded afterwards and prints a
# line of its own with a nought in it.
if [ "${DF3_SMOKE_PATCHSTITCH:-0}" = "1" ]; then
    # THE PATTERN HAS TO SURVIVE THE MESSAGE GROWING, and it did not.
    #
    # It was anchored on the map name being followed straight away by the count,
    # which was true of the first version of that line and stopped being true
    # the moment the grid shapes were added to it - so the lane reported "no
    # count at all" about a run that had printed a perfectly good one. Two other
    # patterns written the same day had the same second fault as well: [0-9]*
    # matches ZERO digits, so a greedy .* in front of it walks past the number
    # and captures nothing at all. Both halves are fixed here - the number is
    # anchored on the words that FOLLOW it, and it has to have a digit in it.
    #
    # Not anchored at the start of the line either: the same message is printed
    # with a colour escape in front of it when stitching hit the ceiling, and a
    # pattern that only matched the plain form would go blind on the one case
    # that most needs reading.
    STITCHED=$(sed -n 's/.*df3_patchstitch: .* \([0-9][0-9]*\) LoD crack(s) stitched.*/\1/p' \
        "$RUN/run.log" | head -1)

    # THE MODEL RUNS HERE TOO, and not only by hand.
    #
    # patch_subdiv_model.py is R_SubdividePatchToGrid and the matching half of
    # R_StitchPatches in python. Its whole worth is that it can be checked, so
    # the lane checks it: --constants fails if the fixture's numbers drift away
    # from the model's copy of them, --check fails if the model stops
    # reproducing the eight corner coordinates gate c23 measured, and --fixture
    # fails if the shape the fixture now describes would not stitch. All three
    # are pure arithmetic and cost milliseconds, and between them they turn "the
    # count came back nought" from a forty-minute gate into a local run.
    python3 "$HERE/patch_subdiv_model.py" --constants \
        || report "the patch fixture and its model disagree about their own numbers"
    python3 "$HERE/patch_subdiv_model.py" --check \
        || report "the patch subdivision model no longer reproduces the engine, so nothing it says about the fixture is worth acting on"
    python3 "$HERE/patch_subdiv_model.py" --fixture \
        || report "the model says the shape this fixture builds cannot stitch"

    if [ -z "$STITCHED" ]; then
        report "the map with two patches in it never reported a stitch count, so either it did not load or R_StitchAllPatches stopped saying what it did"
    elif [ "$STITCHED" -eq 0 ]; then
        report "the two patches produced no LoD cracks at all, so this lane walked past R_StitchPatches without entering it - the fixture is what needs fixing, not the engine. What the engine said about their shapes:"
        grep -h 'df3_patchstitch: .* patch grid(s)' "$RUN/run.log" | head -2 || true
        # AND THE SHAPE OF EACH GRID, not just the range across them. The range
        # cannot say which grid is which, and which side of the seam differs by
        # how much is the whole question when the count comes back nought.
        grep -h -e 'df3_patchstitch: patch grid ' -e 'df3_patchstitch:   corners' \
            "$RUN/run.log" | head -8 || true
    elif [ "$STITCHED" -ne 1 ]; then
        # EXACTLY ONE, not "more than nought". The fixture is built to leave a
        # crack one vertex deep in one place, and the model says so before the
        # engine is asked. A count of two or more means the shape has drifted
        # into something else that also happens to stitch, and a lane that
        # accepts any positive number would never say so.
        report "the two patches stitched $STITCHED time(s) and this fixture is built for exactly one, so the shape it now describes is not the shape it documents:"
        grep -h -e 'df3_patchstitch: patch grid ' -e 'df3_patchstitch:   corners' \
            "$RUN/run.log" | head -8 || true
    else
        echo "  patch stitching: $STITCHED LoD crack(s) closed between two patches"
        grep -h 'df3_patchstitch: .* patch grid(s)' "$RUN/run.log" | head -1 || true
        grep -h -e 'df3_patchstitch: patch grid ' -e 'df3_patchstitch:   corners' \
            "$RUN/run.log" | head -8 || true
    fi

    # NOT AT THE CEILING. The same line turns yellow and carries a second number
    # when stitching gave up at MAX_GRID_SIZE, and a fixture that hits the
    # ceiling is measuring the ceiling instead of the stitching.
    if grep -q 'stopped [0-9]* time(s) at MAX_GRID_SIZE' "$RUN/run.log"; then
        report "stitching ran into MAX_GRID_SIZE on the fixture, which is far too small a map to reach it:"
        grep -h 'MAX_GRID_SIZE' "$RUN/run.log" | head -2 || true
    fi

    if [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_patchstitch.tga" ]; then
        python3 "$HERE/tga_is_a_picture.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_patchstitch.tga" 2 \
            || report "df3_patchstitch is one flat colour, so neither patch is in the frame"
    else
        report "df3_patchstitch was not taken"
    fi
fi

# The map with a sixty-five corner face came up.
#
# Until the cap was removed, ParseFace clamped numPoints to sixty-four and left
# the face's index list alone, so an index naming corner sixty-four pointed past
# the end of the array that had just been allocated one short. The range check
# further down that same function turns that into a DROP rather than a read -
# so the map did not fail to draw, it failed to LOAD, blaming indices that were
# correct all along.
#
# THE POSITIVE HALF IS THE ONE THAT MATTERS. "No error in the log" is satisfied
# by a run where nothing was loaded at all, and this cfg goes on to load a
# second map afterwards, so the process still reaches +quit and still exits
# zero. So the cfg ASKS: "viewpos" is a cgame command that only exists once the
# client is in the world, and it answers with the map's name. The answer is the
# marker - the same one bad_bsp.sh classifies on, and for the same reason.
#
# WHAT IS DELIBERATELY NOT ASSERTED, AND WHY: that the face is in the frame.
# The ring carries the same shader as the floor it sits on, so a photograph of
# it is a photograph of one colour whichever way the check went - and the
# fixture's player model, baked white, is under the camera and would make
# "more than one colour" true even with the face missing entirely. A check that
# cannot fail is worse than no check, because it is counted.
if [ "${DF3_SMOKE_BIGFACE:-0}" = "1" ]; then
    require 'maps/df3_bigface.bsp ('
    forbid 'MAX_FACE_POINTS exceeded'
    forbid 'ParseFace: index'
fi

# The cutscene ended because a key was HELD.
#
# The engine says so itself - "cinematic skip: the use button was held for N
# ms" - because a cutscene that did not end has two causes that look identical
# from outside: the key was not held long enough, and the hold was not noticed
# at all. The line carries the number, so the two are told apart by reading it.
#
# The order of the two checks is the assertion: the tap happens first and
# prints a marker of its own when it is over, so a skip line BEFORE that marker
# is a tap that skipped, which is the behaviour being removed.
if [ "${DF3_SMOKE_CUTSCENE:-0}" = "1" ]; then
    require "cinematic skip: the jump key was held for"

    # AND THE BAR IS ON SCREEN WHILE THE KEY IS DOWN.
    #
    # Not a nicety: a hold with no feedback is worse than the tap it replaces,
    # because the player presses a key, sees nothing happen, and has no way of
    # knowing that holding it would do anything at all. So the indicator is
    # part of the mechanic and is checked like one.
    #
    # The box is the bottom middle of the frame, where the bar is drawn inside
    # the letterbox. --only-inside makes the claim the strong one: not "the
    # frame changed and some of it was here" but "everything that changed is
    # here", which fails if holding the key moved the camera or the scene.
    # ONE OF THE FIVE, and not a particular one.
    #
    # Where in a four-second hold a given frame lands depends on how long that
    # frame took, and the lane cannot know: the hold is a duration in real
    # milliseconds and "wait" counts frames. One shot placed where the bar was
    # expected to be was four hundred milliseconds of eight hundred at thirty
    # frames a second, and past the end of the hold on a machine that did not
    # reach thirty - so the film had ended, there was no bar, and the lane said
    # so. Which was true, and not what it was asking.
    #
    # Five shots across the hold and any one of them will do. That is the same
    # answer the shield lane arrived at for the same reason, and it is written
    # up there: sixteen frames evenly spaced rather than three placed where the
    # effect was expected to be.
    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"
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
        #
        # The old interface has had this rule since 2002; the new one did not,
        # and a menu over a scene the game is directing is a menu that stops the
        # scene it is over. Escape during a cutscene means SKIP, and it still
        # does - what the guard changes is only which of the two the key reaches.
        #
        # Both lines, and the second is what makes the first mean anything: a
        # client where escape never opens the screen in a map passes "it did not
        # open during the camera" every single time.
        # ASKED IMMEDIATELY AFTER A MARKER, and the answer is the next line.
        #
        # "no document is up" is what the inspector says when nothing is open,
        # and on its own it is too ordinary a sentence to require: any lane that
        # probes an element before opening a screen prints it. Pinned to the
        # line after the marker it says exactly one thing - at THAT moment,
        # inside the camera, right after escape, nothing was open.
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
    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"
    USE_BEFORE="$SHOT_DIR/df3_use_before.tga"
    USE_AFTER="$SHOT_DIR/df3_use_after.tga"

    # Half a: script, lost, camera, affect, task, use, remove, kill, move.
    if script_part a; then
    require 'print("!DF3 SCRIPT RAN")'

    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"

    SCRIPT_SHOTS=()
    for shot in 0 1 2 3 4 5 6 7 8 9; do
        SCRIPT_SHOTS+=( "$SHOT_DIR/df3_script_$shot.tga" )
    done

    # The base is the LAST frame rather than a separate one before the script
    # speaks: by then the text has gone and the room is otherwise identical, so
    # what is left between them is the text and nothing else.
    #
    # The floor is low because a line of text is a small part of a frame - it
    # measures 0.16 against 0.00 with nothing on screen - and --drew-only
    # because the fade is in the letters' alpha, which a mean over a box
    # containing mostly room barely moves.
    # --light-ui: the text is drawn over the world, so only the encode is
    # between it and the file. 0.16 against 0.00 is the number in the units the
    # text is written in.
    if ! python3 "$HERE/tga_fade_sequence.py" \
            "$SHOT_DIR/df3_script_9.tga" 0.2,0.1,0.8,0.5 \
            --light-ui "${SCRIPT_SHOTS[@]}" --floor 0.05 --drew-only; then
        report "the script said something and it never reached the screen"
    fi

    # THE SET EXECUTED, WITH THESE OPERANDS - ARC-13, first half.
    #
    # CTaskManager::Set logs the command and both of its arguments at WL_DEBUG,
    # and this lane already runs with g_ICARUSDebug 4, so the log answers the
    # question the screen cannot: did the statement run at all, and did the two
    # strings survive the compiled file. It is a stronger claim than the one over
    # print(), which only says a statement was reached: this one names the values.
    #
    # It is also the half that tells the two failures apart. If this line is
    # missing, the fixture built a malformed block and the interpreter skipped it
    # - which would have gone unnoticed for as long as the other set in this
    # script has, since nothing has ever checked that one. If this line is here
    # and the colour check below is not satisfied, the value reached the game and
    # stopped somewhere after it, which is a defect in the tree rather than in
    # the fixture.
    require 'set( "SET_CENTERTEXTCOLOR", "MAGENTA" );'

    # AND THE COLOUR DOES NOT ARRIVE, WHICH IS ARC-14 AND NOT A CHECK YET.
    #
    # The screen half of this was written, run, and found a defect rather than a
    # green tick. Measured on the bench: the set executes with both operands - the
    # line required above is in the log, immediately before the print - and the
    # text comes out white. Dominant colour in the text box is the room's own
    # rgb(216,216,216) in the frame with text and in the frame without.
    #
    # Reading the path does not explain it. JA's setTable has the parameter, Q3_Set
    # dispatches it with no guard on the entity, SetTextColor accepts "MAGENTA",
    # CG_DrawCenterString is called from cg_draw.cpp and hands textcolor_center to
    # the font, and RE_Font_DrawString calls RE_SetColor with what it is given.
    #
    # The assertion is NOT left here failing. A lane that is red for a defect
    # nobody is fixing today stops every other change in the tree, and a check
    # switched off is worse than one never written. It comes back with the fix,
    # which is what ARC-14 is for; the subtraction it needs is written down there
    # along with the reason the first attempt at it was wrong.
    #
    # What the lane keeps is the claim it can make honestly: set() ran, and both
    # of its strings arrived at the game interface.

    require 'waited on task group "df3_no_such_group", which was never declared'

    # AND camera( ENABLE ) EXECUTED - ARC-13 step two.
    #
    # The log line is the assertion, and it is a stronger one than it looks. Every
    # other statement this fixture writes carries strings and floats that are
    # data; this one carries a TYPE, whose number depends on where two enums in
    # IcarusImplementation.h end - TYPE_ENABLE is 62 today because NUM_IDS is 51.
    # make_test_ibi.py reads both out of the header for exactly that reason, and
    # this line is what says it read them right. A type off by one would run some
    # other camera form, silently, with the arguments of none.
    require 'camera( ENABLE );'

    # AND IT REACHED THE SCREEN, on the number the last round printed.
    #
    # 196412 pixels of a 921600-pixel frame change when the camera comes on, and
    # the control is not "a smaller number" - it is ZERO. The mutation run, with
    # --camera-enable taken out of the fixture, photographed the same two moments
    # five seconds apart and found not one pixel different, because this room
    # holds nothing that moves. So the floor has the widest margin a floor can
    # have, and it is written at fifty thousand rather than at one because a
    # threshold should say what it expects and not merely what it forbids.
    #
    # The order these two arrived in is the point. The log line went in first and
    # alone; this number was PRINTED for a round and turned into an assertion
    # only once both it and its control had been seen. Three commits ago the same
    # lane learnt why, from a check that went green on a build where the thing it
    # was written to catch had been deliberately broken.
    CAM_BEFORE="$SHOT_DIR/df3_cam_before.tga"
    CAM_AFTER="$SHOT_DIR/df3_cam_after.tga"

    if [ ! -f "$CAM_BEFORE" ] || [ ! -f "$CAM_AFTER" ]; then
        report "the camera lane took no pictures either side of camera( ENABLE )"
    elif ! python3 "$HERE/tga_diff_where.py" \
            "$CAM_BEFORE" "$CAM_AFTER" 0.0,0.0,1.0,1.0 50000; then
        report "the view did not change either side of camera( ENABLE ). If the \
log line above is present too, the command reached the game interface and \
stopped there; if it is missing, the script never ran the command at all"
    fi

    # AND use() NAMED SOMETHING AND FOUND IT - ARC-13 step two, second half.
    #
    # The log line is the assertion. It is the first time anything here has run a
    # command that names an entity, and the naming is the part that can go wrong:
    # GetByName upper-cases the string and looks it up in a list keyed by
    # targetname, so a fixture whose prop has no name gets -1 and a script that
    # silently does nothing - which is what every use() in this bench would have
    # done before today, if any had been written.
    USE_BEFORE="$SHOT_DIR/df3_use_before.tga"
    USE_AFTER="$SHOT_DIR/df3_use_after.tga"

    require 'use( "df3_target" );'

    # AND WHERE THAT PROP IS, PRINTED FOR BOTH GAMES - ARC-17, an open question
    # with a free measurement rather than a guess.
    #
    # The first run of this lane on Outcast came back green on every sentence,
    # and with a different number: the same prop, in the same map, photographed
    # by the same camera, is 5700 cyan pixels under Academy and 12882 under
    # Outcast. The camera is not the difference - df3_seam reports 17550
    # neighbouring pairs at the same coordinates with the same light range in
    # both runs, so the framing is identical to the pixel.
    #
    # What has NOT been established is why, and three wrong guesses today say
    # not to make a fourth. The span settles it in one line and costs nothing,
    # because this frame is already taken and already read: a bigger span means
    # the model is drawn larger (scale), the same span with more pixels inside
    # it means coverage or alpha. Whichever it is, it is a difference between
    # the two games in how one entity reaches the screen, and ARC-03 has to know
    # about it before it merges them.
    #
    # Printed, not asserted. The thresholds below hold in both games as they
    # stand - 5000 and 100 with 5700 and 12882 above the floor - but the margin
    # is now uneven between the games, and that is written down rather than
    # tuned blind.
    if [ -f "$USE_BEFORE" ]; then
        echo "use: where the prop is, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$USE_BEFORE" "$( tone 0,1,1 )" || true
    fi

    # AND affect() HANDED ITS BODY TO SOMEBODY ELSE - ARC-13.
    #
    # Two halves, because affect has two ways to go wrong and they look nothing
    # alike. The statement inside the frame ran at all - that is the print, and
    # it can only have been reached through the frame, since nothing else in that
    # script prints. And the target resolved - that is the absent warning, which
    # is what ParseAffect says before fast-forwarding the whole block into a
    # sequence it destroys.
    #
    # The second half is the one that matters. A name that stops resolving takes
    # the BODY with it, silently as far as the screen is concerned, and a lane
    # that only looked for the print would call that a pass on a build where the
    # affect had been aimed at nothing.
    require 'print("!DF3 AFFECT RAN")'
    forbid 'invalid affect() target'

    # AND sound() CARRIED ITS TWO STRINGS - ARC-13, and the honest half of it.
    #
    # See the note over the fixture: nothing on this bench can hear anything, so
    # this says the command ran with the channel and the file the script names,
    # in the order the interpreter passes them on, and it says nothing more.
    require 'sound("CHAN_AUTO", "sound/df3/df3_beep.wav");'

    # AND A TASK GROUP WAS DECLARED, KEPT, AND RUN ON DEMAND - ARC-13 step three.
    #
    # One line proves both commands, which is why the print sits inside the group
    # rather than after it. It cannot be reached by declaring the group - a task
    # group runs nothing until it is asked - and it cannot be reached by a do()
    # that names a group with no body. Only the pair working gets it into the log.
    #
    # And the pair failing is the fault this whole fixture is about. The
    # sequencer's own words for it are "cannot find task group", which it says
    # and then carries on; the lane already asserts the neighbouring case, a
    # wait() on a group nobody declared, and this is the other half.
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
    #
    # 60 uses, the rarest of the task family, and the log is where it ends for
    # now. A declared variable does nothing on its own: what would make it
    # observable is set() writing to it and get() reading it back, and get() is
    # an EXPRESSION - it lives as a member inside another block rather than as a
    # statement - which this fixture writer cannot yet produce.
    #
    # The type is worth the fixture on its own, though. declare() carries a TOKEN
    # id where every other typed command in this file carries a TYPE_ constant:
    # CQuake3GameInterface::DeclareVariable switches on TK_FLOAT and TK_STRING.
    # Getting that wrong declares a variable of a type nothing uses, and the log
    # line still reads correctly - so the fixture pins which enum it came from.
    require 'declare( 6, "df3_var" );'

    # AND THE CONDITIONAL DECIDED - ARC-13 step four.
    #
    # Two claims, and they are not the same claim twice. The else branch ran, so
    # the interpreter reached the conditional and took a branch; and the if
    # branch did NOT, so it took the RIGHT one. A conditional that always falls
    # through to its body satisfies the first on its own, and one that runs
    # nothing at all satisfies the second on its own. Only a comparison that
    # discriminates satisfies both.
    require 'print("!DF3 IF FALSE")'
    forbid 'print("!DF3 IF TRUE")'

    # AND loop() RAN ITS BODY THE NUMBER OF TIMES IT WAS ASKED TO - ARC-13.
    #
    # 87 uses in the retail scripts, and the only statement in this fixture whose
    # assertion is a COUNT rather than a presence. It has to be. A loop that ran
    # once and a loop that ran three times both put the line in the log, and the
    # first is a plausible defect - CSequencer::ParseLoop reads its iteration
    # count out of member zero, and the block it hands on then has a SECOND float
    # appended to it, the sequence identifier the sequencer writes itself. Read
    # the wrong member and the loop runs an arbitrary number of times, and every
    # presence check ever written stays green.
    #
    # Three rather than two, because two is also how many times a body runs when
    # a loop is entered once and re-entered by the block-end marker.
    LOOP_TICKS=$( grep -c -- 'print("!DF3 LOOP TICK")' "$RUN/run.log" || true )
    echo "loop: body ran ${LOOP_TICKS} time(s), asked for 3"
    if [ "${LOOP_TICKS:-0}" -ne 3 ]; then
        report "loop( 3 ) ran its body ${LOOP_TICKS} time(s). If that is zero \
the loop never entered; if it is one the frame around the body was not kept; \
any other number means the iteration count came out of the wrong member"
    fi

    # AND get() FETCHED A NUMBER THE SCRIPT DOES NOT CONTAIN - ARC-13 step four.
    #
    # This is the first EXPRESSION this bench has run. Every other assertion here
    # is about a statement; get() is three members sitting where an argument
    # would be, and CTaskManager::Get walks past the marker and takes the two
    # behind it. Proving that shape once proves the operand side of every command
    # in the file, which is why it is worth its own fixture rather than a line in
    # somebody else's.
    #
    # The value comes from OUTSIDE the script - g_spskill, set to two on the
    # command line - and that is the whole design of the check. A get() that
    # returned a constant would satisfy any assertion written against a number
    # the script itself carries. Two is chosen over the default of zero because
    # zero is what an unregistered cvar, an unfound name and an uninitialised
    # float all read as, so a check written against zero would pass on all three
    # of the ways this can be broken.
    #
    # Six decimal places because that is what Com_sprintf( "%f" ) gives it, and
    # the assertion is written against the string the log really carries rather
    # than against the number that ought to be in it.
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
    #
    # These two used to share a map and a count. See the note over the fixture:
    # the shared number went red without being able to say which command had
    # failed, because both had run and only one prop had gone. A fixture that
    # proves two things with one number cannot name which of the two broke, and
    # for commands whose failure mode is silence that is exactly what it is for.
    #
    # Each prop stands where the use() lane's prop stands, so both numbers are
    # that lane's numbers: 5700 cyan pixels when it is there, 0 when it is not,
    # and thresholds of 5000 and 100 with the whole gap between them.
    #
    # WRITTEN OUT TWICE RATHER THAN LOOPED, and that is not a style choice. The
    # first version built the frame names in a shell loop, and tools/ci's shots
    # check went red on all four of them: it reads this file for the literal name
    # of every frame the bench photographs and refuses one that nothing ever
    # opens, because a frame nobody reads cannot disagree with anything. A loop
    # hides the names from it. The checker was right and the loop went.
    RM_BEFORE="$SHOT_DIR/df3_rm_before.tga"
    RM_AFTER="$SHOT_DIR/df3_rm_after.tga"

    if [ ! -f "$RM_BEFORE" ] || [ ! -f "$RM_AFTER" ]; then
        report "the remove lane took no pictures either side of remove()"
    else
        RM_CYAN_BEFORE=$( python3 "$HERE/tga_count_colour.py" "$RM_BEFORE" "$( tone 0,1,1 )" )
        RM_CYAN_AFTER=$( python3 "$HERE/tga_count_colour.py" "$RM_AFTER" "$( tone 0,1,1 )" )
        echo "remove: cyan ${RM_CYAN_BEFORE} before, ${RM_CYAN_AFTER} after"

        # AND THE SECOND SHOT HAS TO STILL BE THE ROOM. This is a correction,
        # and it was found the only way this kind of thing is found - by a
        # mutation that should have gone red and did not.
        #
        # "The prop is gone" was measured as "the frame holds almost no cyan",
        # and a frame that is not the map at all holds none either. The mutation
        # made remove() raise a game error; the error is an ERR_DROP, so the
        # engine printed it, dropped to the menu and carried on to the next map
        # in the console script. The after shot was of the MENU. Cyan went to
        # zero, the check passed, and the thing it exists to catch had happened.
        #
        # So the room is a witness now. The prop covers about one part in
        # seventy of the frame, so the dominant colour of both shots is the room
        # and not the prop, and it has to be the same colour in both. A dropped
        # server, a failed load, a black frame - none of them keep it.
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

    if [ ! -f "$KL_BEFORE" ] || [ ! -f "$KL_AFTER" ]; then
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
    #
    # 372 uses, and the first command in this file with a vector in it. The log
    # line is what can be claimed today: the command ran, three floats and a
    # duration came out of the compiled file, and they came out in the right
    # order - which is not a small claim, because the engine reads vectors two
    # different ways one file apart (GetVector compares the member's DATA to
    # TK_VECTOR, EvaluateConditional switches on its ID), and a fixture built
    # from one of them misparses in the other.
    #
    # AND THE PROP WENT WHERE IT WAS SENT - the claim is right, the numbers
    # under it were taken DURING the move, and the box is being rewritten.
    #
    #     before:  5700 cyan pixels, rows 426..500, centre y 0.644
    #     after:   5776 cyan pixels, rows 330..405, centre y 0.511   <- mid-move
    #
    # Those were read at 200 wait-units, which is 2500 ms after the first
    # picture against a script that waits three seconds before moving at all.
    # The prop was still travelling. The box passed anyway because it is loose,
    # and a box that passes on an unfinished move is not saying what the
    # sentence beside it says.
    #
    # MEASURED AT REST ON BOTH GAMES, and the box below is written from those
    # four numbers rather than from any arithmetic:
    #
    #     before        Academy 426..500      Outcast 404..516
    #     after, rest   Academy 275..349      Outcast 175..288
    #
    # The two games differ because their cameras do - ARC-17, cg_thirdPerson
    # defaults to 1 in Academy and 0 in Outcast, so Academy watches from 240
    # units and Outcast from 160. One box has to hold both, and it does:
    # 0.20..0.53 of the frame is rows 144..382, and the union of the two resting
    # places is 175..349. Thirty-one rows of margin above, thirty-three below.
    #
    # AND THE MARGINS ON THE FAILING SIDE ARE THE POINT, since a box that cannot
    # fail is not a check:
    #
    #   prop never moved     Outcast 404, twenty-two rows past the floor at 382
    #   prop moved half way  Outcast 402, twenty rows past it; Academy 424,
    #                        forty-two rows past it
    #
    # The old box was 0,0,1,0.59 - rows 0..424 - and the unmoved prop cleared it
    # by ONE ROW. It passed its mutation, and it would have gone on passing it
    # while the thing it measured drifted by two rows in either direction. The
    # before box had the same disease: 0.56 is row 403, and Outcast's prop
    # starts at 404.
    #
    # Lerp2Pos does move a misc_model_breakable, and it moves it by the whole
    # sixty-four units asked for. So the number becomes an assertion, and it is
    # written as two boxes rather than as a difference of centroids: --inside
    # asks that EVERY cyan pixel be in its box, and a centroid cannot say "and
    # nothing landed outside" - a shape half of which has not moved still
    # averages to somewhere plausible.
    #
    # The boxes sit in the twenty-one rows between the two positions, so each has
    # its own margin and neither is written at the measurement.
    #
    # AND IT HAS BEEN SEEN RED, by the mutation described over the fixture: the
    # statement moved OUT of its affect and otherwise untouched. That mutation
    # leaves the log line below alone - the interpreter runs the command either
    # way - and takes only the second box, which is the whole point of having
    # both halves. The first box is untouched too: the prop starts low whatever
    # the statement is addressed to.
    require 'move( <0.000000 160.000000 32.000000>, 1000.000000 );'

    MV_BEFORE="$SHOT_DIR/df3_mv_before.tga"
    MV_AFTER="$SHOT_DIR/df3_mv_after.tga"
    if [ ! -f "$MV_BEFORE" ] || [ ! -f "$MV_AFTER" ]; then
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
    #
    # The reason this is measured rather than calculated is written out in the
    # play() note: a calibration of rows per unit taken from a mid-flight
    # picture is wrong by whatever fraction of the motion had happened, and one
    # was, and it turned a perfectly correct motion file into a mystery for two
    # rounds.
    if [ -f "$MV_AFTER" ]; then
        echo "move: where the prop rests, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$MV_AFTER" "$( tone 0,1,1 )" || true
    fi
    fi

    # Half b: play, rotate, wrand, flush, run.
    if script_part b; then

    # AND play() NAMED A MOTION FILE AND THE LOADER FOUND IT - ARC-13, 109 uses.
    #
    # TWO SENTENCES, AND THEY FAIL DIFFERENTLY, which is the whole reason there
    # are two. The first says the command ran carrying both of its strings. The
    # second says the file behind the second string was actually opened.
    #
    # The order of those strings is the trap. play() and sound() look like
    # twins - two strings, one log line - and the interpreter hands them on in
    # OPPOSITE orders: Play( guid, owner, sVal, sVal2 ) against ( type, name ),
    # PlayIcarusSound( guid, owner, sVal2, sVal ) against ( name, channel ). A
    # fixture written from the neighbour gets both backwards, and the log line
    # it produces still reads perfectly well.
    #
    # THE SECOND SENTENCE EXISTS BECAUSE THE GAME SIDE IS MUTE.
    # CQuake3GameInterface::Play is
    #
    #     if ( !Q_stricmp( type, "PLAY_ROFF" ) )
    #         if ( G_LoadRoff( name ) )
    #             ...start it...
    #
    # with no else on either if, so a wrong type or a missing file runs the
    # command, prints the whole log line, and does nothing at all. The LOADER,
    # though, is not mute: both games print "Could not open .ROF file" when the
    # name misses. So a missing asset is catchable here even though a missing
    # effect is not, and that is what the forbid buys.
    require 'play( "PLAY_ROFF", "df3_up" );'
    forbid 'Could not open .ROF file'

    # AND THE PROP WENT WHERE THE MOTION FILE SENT IT - the third sentence, and
    # the one that took three rounds to earn.
    #
    # MEASURED AT REST ON BOTH GAMES, four numbers, nothing calculated:
    #
    #     before        Academy 426..500      Outcast 404..516
    #     after, rest   Academy 246..321      Outcast 132..245
    #
    # Seventy-six units of travel, not eighty: G_Roff clears trDelta on the
    # twentieth frame and returns before that frame's hundred milliseconds are
    # integrated, so the prop rests one frame short of the file's total. That is
    # the engine being consistent, not a fault, and the box is written where the
    # prop actually stops.
    #
    # 0.14..0.49 of the frame is rows 101..353. The union of the two resting
    # places is 132..321: thirty-one rows of margin above, thirty-two below.
    #
    # AND THE FAILING SIDE, because a box that cannot fail is not a check:
    #
    #   never played     Outcast 404, fifty-one rows past the floor at 353
    #   played half      Outcast 381, twenty-eight rows past it;
    #                    Academy 410, fifty-seven rows past it
    #
    # The half-way case matters more here than it looks. A picture taken while
    # the prop is still travelling is exactly what produced two rounds of
    # nonsense on this fixture, and this floor is where such a picture is caught
    # rather than averaged into something plausible.
    PL_BEFORE="$SHOT_DIR/df3_pl_before.tga"
    PL_AFTER="$SHOT_DIR/df3_pl_after.tga"
    if [ ! -f "$PL_BEFORE" ] || [ ! -f "$PL_AFTER" ]; then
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
    #
    # The log line is the claim this round. It says the command ran, that three
    # floats and a duration came out of the compiled file, and that they came
    # out in the order the interpreter reads them - which is not a small claim
    # here, because rotate reads a vector the same way move does and PRINTS it
    # differently. Commas rather than spaces, an int duration rather than a
    # float, and no space before the semicolon. Assert move's spelling here and
    # the lane goes red on punctuation.
    require 'rotate( <0.000000,45.000000,0.000000>, 1000);'

    # AND random() INSIDE wait() ROLLED ONCE - printed, not asserted yet.
    #
    # Three numbers, and each says something the others cannot:
    #
    #   how many times "wait( N )" appears   the line is printed on the frame
    #                                        the statement starts and on no
    #                                        other, so more than one means the
    #                                        wait restarted
    #   what N is                            it has to land between 500 and
    #                                        1500. A sentinel used as a
    #                                        duration would show as 34000000
    #                                        here and is the failure this pair
    #                                        exists to catch
    #   whether the second print arrived     which is the same statement said
    #                                        from the other end
    #
    # Printed because nobody has seen these numbers yet, and this file has spent
    # six rounds in two days learning what asserting an unseen number costs.
    # THE RAW LINES, NOT A SUMMARY, and the first round taught why.
    #
    # The summary was "sort | uniq -c", and its output sorts by the whole line -
    # count first. So on one game the group with a count of one came out at the
    # top and on the other it did not, and a reader looking at the first two
    # groups would have concluded that one game never rolled at all. It was the
    # printing that differed, not the engine.
    #
    # Every line carries the sequencer's own timestamp in brackets, and that is
    # the thing a count cannot say: the line is written only when the statement's
    # timestamp equals the current time, so one line per statement, at the frame
    # it started. Whether a line is missing and whether it sorted out of view are
    # different facts and now they look different.
    WRAND_WAITS=$( grep -c -- 'wait( ' "$RUN/run.log" || true )
    echo "wait-random: every wait line in this run, as it was written"
    grep -h -o -- 'wait( [0-9]* ); \[[0-9]*\]' "$RUN/run.log" | sed 's/^/  /' || true
    WRAND_BEFORE=$( grep -c -- 'print("!DF3 RANDOM BEFORE")' "$RUN/run.log" || true )
    WRAND_AFTER=$(  grep -c -- 'print("!DF3 RANDOM AFTER")'  "$RUN/run.log" || true )
    echo "wait-random: BEFORE ${WRAND_BEFORE} time(s), AFTER ${WRAND_AFTER} time(s), \
${WRAND_WAITS} wait line(s) in the whole run"

    # MEASURED ON BOTH GAMES AND NOW ASSERTED. Academy rolled 996, Outcast 1108,
    # one line each, both inside the 500 to 1500 the fixture asks for, both with
    # their prints either side. The two games use different sentinels and both
    # are internally consistent, which is what makes the merge dangerous rather
    # than broken.
    #
    # THE COUNT IS IN THE RANGE, NOT OF THE LINES. Every other wait in this run
    # is a fixed 2000 or 3000, so counting lines whose duration falls between
    # 500 and 1500 counts exactly the rolls - one - and does it without knowing
    # where in the log they sit.
    #
    # AND THAT IS WHAT THE FAILURE LOOKS LIKE. Get the sentinel wrong in a merge
    # and the first check finds data that does not equal it, uses the sentinel
    # itself as the duration, and the line reads wait( 16777216 ) or
    # wait( 34000000 ) - outside the range, so the count goes to zero - and the
    # second print never arrives, because a wait of nine hours does not end.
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
    #
    # The prop is a flat square facing the camera, so a yaw narrows it without
    # moving it: the columns should close in while the rows stay put. Forty-five
    # degrees rather than ninety on purpose - ninety is edge-on, and edge-on
    # looks exactly like the prop that remove() deletes four maps up.
    #
    # Printed rather than asserted because the last two commands that were
    # asserted from arithmetic cost three rounds between them, and the number
    # that settled it came from a picture of something at rest on BOTH games.
    RT_BEFORE="$SHOT_DIR/df3_rt_before.tga"
    RT_AFTER="$SHOT_DIR/df3_rt_after.tga"
    if [ ! -f "$RT_BEFORE" ] || [ ! -f "$RT_AFTER" ]; then
        report "the rotate lane took no pictures either side of rotate()"
    else
        echo "rotate: the prop before, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$RT_BEFORE" "$( tone 0,1,1 )" || true
        echo "rotate: the prop after, in $GAME_ID"
        python3 "$HERE/tga_colour_where.py" "$RT_AFTER" "$( tone 0,1,1 )" || true

        # AND THE TWO QUESTIONS THE LINE ABOVE CANNOT TELL APART.
        #
        # The first round printed "rgb(0, 232, 232) absent" after the turn, on
        # BOTH games, where forty-five degrees of yaw should have left a narrower
        # square in the same rows. Two different things look exactly like that
        # and tga_colour_where cannot separate them, because it is asked for one
        # exact colour:
        #
        #   the prop is not drawn      - the turn went further than asked, or a
        #                                one-sided face turned away
        #   the prop is drawn OTHER    - the shade depends on the face's normal,
        #                                and the normal is what just moved
        #
        # The second would mean the exact-colour tool is unfit for rotations in
        # general rather than unfit for this fixture, which is worth knowing
        # before another check is built on it.
        #
        # So: the dominant colour in the box the prop occupied answers the
        # second, and the count of changed pixels answers the first. If the prop
        # vanished, the change is about its own area - 5700 in Academy, 12882 in
        # Outcast - and centred on it. If it only changed shade, the dominant
        # colour in that box is not the room's.
        #
        # The boxes are per game because the cameras are: ARC-17, cg_thirdPerson
        # defaults to 1 in Academy and 0 in Outcast, so the same prop covers
        # 545..620 x 426..500 in one and 497..610 x 404..516 in the other. A box
        # wide enough for both would be mostly room, and the room would win the
        # vote before the question was asked.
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
    #
    # MEASURED BOTH WAYS BEFORE BEING ASSERTED, and it took two rounds:
    #
    #     FLUSH,  Academy   flushing ran, queued did NOT run
    #     FLUSH,  Outcast   flushing ran, queued did NOT run
    #     INSERT, Academy   flushing ran, queued ALSO RAN
    #
    # so the type discriminates: with INSERT the queued statement survives the
    # second affect and arrives, with FLUSH it is discarded. That is the whole
    # difference between Flush() and Recall() in CSequencer::Affect, and it is
    # now visible rather than argued.
    #
    # WHY THE FIRST ATTEMPT'S MUTATION CAME BACK GREEN, because it is a failure
    # mode worth naming: the queued statement sat behind wait( 4000 ) and the map
    # ended before it could arrive. The mutation was not showing that the check
    # cannot fail - it was showing that the run was too short to see the
    # evidence. A green mutation says one of those two things and does not say
    # which, and the only way to tell them apart was to print what happened
    # instead of asserting it. At 1000 the queued statement lands inside the
    # map's time; nothing else changed, and both affects still execute in the
    # same tick, so the flush still precedes it whatever its delay.
    #
    # Two sentences, and only together do they say anything. The queued print
    # being absent proves nothing on its own: a script that died at the first
    # statement leaves it absent too, and so does a map that never loaded. The
    # print that did the flushing being present is what rules those out.
    require 'print("!DF3 AFTER FLUSH")'
    forbid 'print("!DF3 STILL QUEUED")'

    # AND run() PULLED IN A SECOND FILE AND EXECUTED IT - ARC-13, 61 uses.
    #
    # The print lives in df3_runee.ibi and nowhere else, so it can only reach
    # the log through the run() in df3_run.ibi: the call resolved, the file
    # loaded, the stream spliced, and a statement out of it ran.
    #
    # The forbidden line is ParseRun's own words for the failure it is loud
    # about. It is worth asserting separately because the two failures look
    # nothing alike from outside: a name that does not resolve says this and
    # stops, while a file that loads but is empty says nothing at all and also
    # produces no print.
    require 'print("!DF3 RUN RAN")'
    forbid "could not open file"
    fi

    # Half a again: the second half of the use check.
    if script_part a; then

    # AND THE PROP IS GONE, on the numbers the last round printed.
    #
    #     use worked:   5700 cyan pixels before, 0 after
    #     use missed:   5700 before, 5776 after
    #
    # The second line is the control, and it is a better one than a build with
    # the command deleted: the mutation aimed use() at a name no entity has, so
    # the interpreter ran the command, the game looked the name up, GetByName
    # returned -1, and nothing happened - which is exactly the failure this whole
    # fixture exists to make visible, since it is the one that leaves no trace.
    #
    # So: the prop is there before, and gone after. Five thousand and a hundred
    # rather than 5700 and 0, because a check should have room between what it
    # expects and what it forbids - and the two cases are 5776 apart.
    if [ ! -f "$USE_BEFORE" ] || [ ! -f "$USE_AFTER" ]; then
        report "the use lane took no pictures either side of use( \"df3_target\" )"
    else
        USE_CYAN_BEFORE=$( python3 "$HERE/tga_count_colour.py" "$USE_BEFORE" "$( tone 0,1,1 )" )
        USE_CYAN_AFTER=$( python3 "$HERE/tga_count_colour.py" "$USE_AFTER" "$( tone 0,1,1 )" )
        echo "use: cyan ${USE_CYAN_BEFORE} before, ${USE_CYAN_AFTER} after"

        # THE THIRD LANE OF THIS SHAPE, and it was found by looking rather than
        # by failing. See the note over the remove lane: "the prop is gone" was
        # measured as "the frame holds almost no cyan", and a frame that is not
        # the map holds none either. remove(), kill() and use() were written
        # from one template and inherited one hole; the sweep that found this
        # one also cleared move() and play(), which ask for the prop to be
        # somewhere rather than nowhere and cannot be fooled the same way.
        USE_ROOM_BEFORE=$( python3 "$HERE/tga_dominant.py" "$USE_BEFORE" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        USE_ROOM_AFTER=$( python3 "$HERE/tga_dominant.py" "$USE_AFTER" \
            | sed -n 's/.*dominant rgb(\([0-9, ][0-9, ]*\)).*/\1/p' )
        echo "use: room rgb($USE_ROOM_BEFORE) before, rgb($USE_ROOM_AFTER) after"

        if [ "$USE_CYAN_BEFORE" -lt 5000 ]; then
            report "the use lane's prop was not on screen before use() was \
called, so what happened to it afterwards says nothing"
        elif [ -z "$USE_ROOM_AFTER" ] || [ "$USE_ROOM_BEFORE" != "$USE_ROOM_AFTER" ]; then
            report "the use lane's second shot is not the same room as its \
first: rgb($USE_ROOM_BEFORE) became rgb($USE_ROOM_AFTER), so the frame cannot \
be asked what happened to the prop"
        elif [ "$USE_CYAN_AFTER" -gt 100 ]; then
            report "the prop use( \"df3_target\" ) names is still there \
afterwards. If the log line above is present too, the command reached the game \
and the game found nothing under that name; if it is missing, the script never \
ran the command at all"
        fi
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
    SHOT_DIR="$RUN/home/$HOME_DATA_NAME/screenshots"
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
    OFF="$RUN/home/$HOME_DATA_NAME/screenshots/df3_goggles_off.tga"
    ON="$RUN/home/$HOME_DATA_NAME/screenshots/df3_goggles_on.tga"

    # THE RENDERER HALF RAN, and the line comes from where the flag is READ.
    #
    # A frame cannot answer this: the game draws its own overlay on top of the
    # goggles - a retail sprite this fixture does not have, so it arrives as a
    # flat dark rectangle over most of the screen - and that overlay is what a
    # picture of this mostly is.
    #
    # The first version of this check printed from the function that switches
    # the goggles ON, and it could not fail: with the renderer flags deliberately
    # removed, the line still appeared and the frame still changed by 170 in the
    # mean. Reporting from the consumer is the whole difference.
    require 'LA goggles: clearing to fog'

    if [ ! -f "$OFF" ] || [ ! -f "$ON" ]; then
        report "the goggles were not photographed both ways"
    else
        # AND THE FRAME IS AMBER, in the strip the overlay does not cover -
        # BEN-70 and BEN-72, and the old box was in the wrong place.
        #
        # WHAT THE PICTURE ACTUALLY CONTAINS, looked at rather than reasoned
        # about. The game paints its own goggle overlay on top, and in this
        # fixture that is a missing retail sprite: it arrives as a huge dark
        # rectangle with a WHITE BORDER, covering most of the screen, and the
        # amber is left visible only in a narrow strip down each edge. The old
        # box - 0.85..0.95 across - sat on that white border, not on the amber.
        # 2160 of its 9216 pixels were pure white in every channel.
        #
        # That is BEN-72's "unexplained white area", and it is also why BEN-70
        # was right to object to the check. tone.py maps a saturated level to the
        # SMALLEST light that could have produced it, so a mean taken in light
        # over a box with saturated pixels in it averages lower bounds together
        # with real values and is neither. It made the red half read as though
        # the goggles brightened red - 191 to 207 - and gave the blue half a
        # forty-four fold margin on a bound written for a two-fold one. A gate
        # with a margin like that catches nothing.
        #
        # THE NEW BOX HAS NO SATURATED PIXEL IN IT: 9288 pixels of the right-hand
        # amber strip, zero at 255 in any channel with the goggles on or off. So
        # --light means what it says here.
        #
        # And what it says, measured, is better than the old check could have
        # asked for. In light:
        #
        #   red     190.06 -> 190.06   unchanged, exactly
        #   green   190.06 -> 108.28   0.570 of what it was
        #   blue    190.06 ->  17.65   0.093 of what it was
        #
        # The fog is declared 0.75 0.42 0.07. Divide by the red: 1.000, 0.560,
        # 0.093. The frame reproduces the material's own ratios to the third
        # decimal, and it is a MULTIPLY - the goggles do not add amber, they take
        # green and blue away, which is what a coloured fog over a grey scene
        # does and is the opposite of what the old check asserted.
        #
        # Three channels and not two, and red is bounded on BOTH sides at nearly
        # nothing: "red did not move" is the strongest of the three statements,
        # because a term that lifted the whole frame would move it and an overlay
        # that covered the box would move it a lot.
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
#
# One line, and it is worth a check because the alternative is finding out from
# a screen that does not draw. RmlUi is fetched at configure time rather than
# vendored, so "is it there" is a question about somebody's network as well as
# about the code.
# THE HEAD-UP DISPLAY'S LAYOUT WAS READ - AND IT IS NOT READ ANY MORE.
#
# Three checks stood here over the life of the move off the old menu system: an
# in-engine comparison of the new reader against the old one, on in every lane
# of every sweep; a lane of its own comparing the two PAINTERS pixel for pixel;
# and this line, which said the layout files were found and how much came out of
# them. The first two went when there was nothing left to compare against, and
# both had earned themselves - the comparison caught item rectangles in a menu
# file being written RELATIVE to the menu, which put every element twenty units
# up and to the left in the reader's first version.
#
# The third goes now, with the reader. rml/hud.rml and rml/select.rml carry
# their geometry in a stylesheet and no layout file is opened by anything, so
# the line this required is one the engine can no longer print. It stayed one
# commit too long and took four lanes red with it, which is the check working:
# an assertion about a thing that has been deleted fails loudly rather than
# passing on into a sweep that proves nothing.
forbid 'disagrees for'

# WHAT THE HEAD-UP DISPLAY ACTUALLY DREW, and it is here to survive its own
# rewrite.
#
# The display is moving out of both cgames and into one RmlUi document in the
# client. Everything this bench knew about it before was PIXELS - df3_inmap
# counts rgb(124, 170, 231) and never reads a digit - and pixels are exactly
# what a redesign is allowed to change. So the whole instrument would have gone
# out with the art it was measuring, on the commit where it was needed most.
#
# cl_hudTrace prints one line whenever the mode or the numbers the display
# puts on the screen change, and every draw reports the number IT committed to drawing,
# past its own early returns. That is deliberate and it is not the same as
# printing cg.snap->ps: the snapshot says the values were AVAILABLE, and what
# has to be caught here is that they were DRAWN. Delete the health draw and the
# playerState still has 100 in it.
#
# Which is what makes this check red on the right mutation: a field nobody
# reported stays -1, so "health=100 armor=25" becomes "health=-1 armor=25" and
# the pattern below stops matching.
#
# The line format is the contract across the move. It reads the same in cgame
# today and in the client afterwards, so this check is not rewritten in the
# middle of the change it exists to guard - which is the failure mode that took
# the two painter comparisons above out of service.
#
# Health and armour only. Ammunition is -1 with a sabre drawn and force power is
# -1 for a player who knows no powers, and both are true of some lane somewhere;
# pinning them here would be a check that reports the fixture's loadout. The
# two that are always drawn are the two asserted.
# NOT ON AN INSTALL THAT WAS NEVER GIVEN THE DISPLAY. smokemanifest hands the
# run nine of the twenty files the build ships and keeps back, on purpose, the
# interface documents - rml/hud.rml among them. The checks below arrived with
# the display's move to the client (0693d1d, 6 September) and asked every lane
# for a display, that one included, so it went red on its own fixture: no
# trace, no "showing rml/hud.rml", a world frame with seven colours. There the
# right answer is the other one - the file is reported missing - and that is
# what is asked instead.
HUD_EXPECTED=1
if [ "${DF3_SMOKE_MANIFEST:-0}" = "1" ]; then
    HUD_EXPECTED=0
fi

HUD_TRACE_ANY=$( grep -c -E 'DF3HUD ' "$RUN/run.log" || true )
HUD_TRACE_DREW=$( grep -c -E 'DF3HUD mode=[a-z]+ health=[0-9]+ armor=[0-9]+' "$RUN/run.log" || true )

# THE MODE IS A THIRD ARM AND NOT A LONGER PATTERN, and the reason is that the
# three states answer different questions. Nothing at all means the trace is
# unwired; numbers missing means the display ran without drawing them; a mode of
# "none" means the display never reached the function that decides which of the
# five states it is in - which is a different fault with a different fix, and
# rolling it into one pattern would report all three as the same sentence.
#
# "foot" and not "any mode": on this fixture it is the only one reachable. Four
# of the five need a vehicle, a turret or a gun chair, and a bench that walks
# around a white room has none of them. Saying so here is better than a check
# that looks general and only ever tests one branch - see the note in the mode
# reporter about why that is worth knowing before the display moves.
HUD_TRACE_FOOT=$( grep -c -E 'DF3HUD mode=foot ' "$RUN/run.log" || true )

# FORCE POWER, AND IT IS THE ONE NUMBER THAT PROVES THE MOVE.
#
# The other three ride in stats[], which has crossed the wire since 1999. Force
# power did not: it was declared in playerState_t and absent from
# playerStateFields[], because in single player cgame could reach the game's
# own copy and never needed it sent. The client cannot, so the display drew it
# from a number that had to be added to the protocol for this.
#
# A client that cannot see it reports 0, not -1: the field exists and reads
# zero. So the assertion is that it is NOT zero - the fixture player has force
# power, and a display that shows none is a display reading an empty wire.
HUD_TRACE_FORCE=$( grep -c -E 'DF3HUD .*force=[1-9][0-9]*' "$RUN/run.log" || true )

# THE FIFTH ARM ASSERTS AN ABSENCE, and that is not a weaker thing to assert.
#
# value= is the health of whatever the player is INSIDE - a gun chair, an ATST,
# a turret, a vehicle - as a percentage. On this fixture there is nothing to be
# inside, so the only correct answer is -1, and that is precisely what makes it
# checkable here: four of the five modes are unreachable in a white room, but
# "there is no such thing and the display says so" is reachable in every lane.
#
# What it catches is the one mistake this design invites. The game sets the
# value inside the branch that decides the mode, and a branch that sets a mode
# without setting a value would leave the PREVIOUS frame's number under the
# CURRENT frame's label - a stale percentage that looks like a real reading. So
# the value is cleared to -1 before the branches rather than by each of them,
# and this arm is what proves the clearing happens: delete that one line and
# the slot reads 0, which is a plausible-looking "the chair is destroyed".
#
# Written as "no line carries a value other than -1" rather than "some line
# carries -1", because the fault is a line that has the wrong value, not a run
# that lacks the right one.
HUD_TRACE_VALUE_BAD=$( grep -c -E 'DF3HUD .*value=(-[0-9]*[02-9]|-[0-9]{2,}|[0-9])' "$RUN/run.log" || true )

# THE RIDER'S FOUR NUMBERS, AND THE SAME BARGAIN AS value= ABOVE.
#
# veh= packs speed and turbo, guns= packs the vehicle's two guns, and both are
# -1 for a player who is not riding. This fixture is never riding: a vehicle
# needs a Ghoul2 model with a skeleton and a .veh description, which are retail
# assets and cannot be in this tree, so the WHOLE of the vehicle display is
# beyond what any lane here can exercise. Measured before it was written down -
# see DF3-HUD-Measured.md section 28.
#
# So this arm asserts the absence, exactly as value= does, and it is worth
# having for exactly the same reason: it catches a branch that sets a mode and
# forgets to clear what belongs to another one. What it does NOT do is prove
# that a real rider sees the right numbers. Nothing here can, and saying so
# here is better than a check that looks like it covers the vehicle display.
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
#
# The number checked is one report per map load. That catches the two ways this
# instrument can rot without anybody noticing - a transition that stops
# reporting, and a report that fires twice for one load - and it is the pair of
# claims that matter, because the instrument exists to compare ONE load against
# another. A phase table that is silently missing the transitions is worse than
# no table at all: the loads it does describe look like the whole story.
#
# The phase names are required by name rather than counted, so a phase that
# stops being timed is named in the failure instead of showing up as a number
# that got smaller.
# Counted against the gamecode starting rather than against "Server: <name>",
# and the difference is a map in this very fixture: df3_smoke.bsp is truncated
# on purpose, so the server announces it, the collision reader refuses it and
# the level never happens. It prints a Server: line and no report, correctly,
# and a check written against Server: lines would call that a missing report
# for ever.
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
#
# This counted the layout reader's load lines against the number of times the
# renderer came up. It caught a real defect: the reader's first version decided
# whether to load by asking whether it had any menus, so a file with none in it,
# or a missing one, was re-read on every one of the forty-one lookups a frame -
# five identical load lines in five consecutive frames. The ceiling was the
# renderer's start count because the layout holds shader handles, which
# vid_restart rebuilds; written as "exactly one" it went red on the vid_restart
# lane the first time a full run covered both, and the lane was right.
#
# The reader is gone and so is the line it counted. What replaces the question
# is below: the documents are asked for by name and RmlUi says so.
require 'RmlUi: '

require 'debugview: roughness'
SHOTS+=( "df3_debugview 2" )

# The world, and then the sky over it.
#
# Both of these are new because until now neither was drawn. The map's floor had
# never been on screen: the fixture's one BSP node split on plane 8, which its
# own comment called the floor and which is the ceiling, so every camera stood in
# the solid leaf - no cluster, no PVS, no surfaces. What the in-map check tested
# for weeks was the head-up display over the renderer's clear colour, and it
# passed, because a frame with a head-up display in it is a frame.
#
# So: the floor is white and near the bottom of the view, and the sky face
# straight ahead is the green one with its black stripe down the left. Positions,
# not just presence - a sky face drawn upside down or on the wrong axis has
# exactly the same pixels as a correct one, which is the whole reason the faces
# are not flat colours.
#
# The count is the second half of that, and it is here because the position on
# its own was satisfied by the wrong thing for months. The floor was wound
# backwards, so it was culled and never drawn once; what the centroid check kept
# finding was a white shape of about six and a half thousand pixels near the
# bottom of the frame that is not the floor at all. Changing the floor's shader
# left the frame byte for byte identical, which is what finally settled it.
#
# A drawn floor is a quarter of a million pixels. A hundred thousand is well
# under that and far above anything else white in the frame, so the check can no
# longer be answered by something standing in the right place.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" ]; then
    # Both lightmap lanes are excluded, not just the one. The floor in either of
    # them is lit by a page rather than painted white, so the white checks below
    # are asking about a fixture that is not the one running - and the first
    # attempt at the HDR lane forgot the second name here and duly failed on a
    # white floor that was never supposed to be white.
    if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
        # A third fixture with a floor that is not white, and it says the same
        # thing in its own terms. This one's floor is rgbGen const 0.12 with a
        # dynamic light on top of it, so what is left at exactly the colour that
        # 0.12 gives is the part the canopy shadows: the base pass and nothing
        # else. A culled floor has none of it, and neither has an unlit one.
        #
        # The colour is asked for through tone(), not written out. It used to be
        # 30 - 0.12 times 255 - and the day a tone curve went on by default it
        # became 112 without one thing about the shadow changing. See the note
        # beside tone() above.
        #
        # Kept rather than skipped, because "this lane is different" is how a
        # check that every other lane depends on quietly stops covering one of
        # them.
        # TWO LEVELS OF TOLERANCE, and it is the width of one specific gap.
        # tone.py does this arithmetic in double precision; the renderer does it
        # in a half-float colour buffer and a float32 shader, and rgbGen const
        # is itself stored as a byte on the way in - 0.12 becomes 30 out of 255
        # before it is anything else. Between them that is a level or two, and
        # measured here it is exactly that: 110 against a computed 112. It is
        # nowhere near any of the things this check exists to catch, each of
        # which moves the floor by a hundred levels or takes it away entirely.
        SHADOW_FLOOR="$( tone 0.12,0.12,0.12 )"
        if ! python3 "$HERE/tga_has_colour.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$SHADOW_FLOOR:15000" --tol 2; then
            report "the shadowed floor is not in df3_inmap.tga at the colour its base \
pass alone would give, so either the floor is not drawn or nothing is shadowing it"
        fi
        if ! python3 "$HERE/tga_colour_where.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$SHADOW_FLOOR@0.2,0.6,0.8,1.0" --tol 2; then
            report "the shadow in df3_inmap.tga is not on the floor in front of the camera"
        fi
    elif [ "${DF3_SMOKE_LIGHTMAP:-0}" != "1" ] && [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" != "1" ]; then
        # THE FLOOR, BY DOMINANCE. It used to be asked for as exactly white,
        # which was true of a renderer that clipped everything bright to one
        # and is not true of one with a tone curve - the floor is the brightest
        # large thing in the lower middle of the screen either way. Both halves
        # of the old pair are still here: it covers most of the box, and its
        # centre of mass is in front of the camera.
        # Six tenths and not eight: the light volume lane draws a beam across
        # this very box, and a floor with something standing on it is still a
        # floor. What the number is guarding against is a floor that was culled
        # away, which leaves a few per cent, not six tenths.
        #
        # AND A COARSER BUCKET WHERE A BEAM CROSSES IT, which is a change the
        # tone curve forced and is the right reading rather than a concession.
        # An additive beam over a white floor used to saturate: every pixel it
        # touched went to 255, the same value as the floor beside it, one
        # bucket, dominance 0.75. A curve is precisely the thing that stops
        # "bright" and "brighter" being the same pixel, so the beam now GRADES
        # across the floor - 205 beside it, 225 under it, a dozen values in
        # between - and at a bucket of eight that one surface counts as a dozen
        # colours and its dominance falls to 0.52. Nothing about the floor
        # changed. At a bucket of 64 the grading is one bucket again and the
        # answer is 0.755, which is the three-white-bands-to-one-dark the
        # texture is written with. The plain lanes keep the fine bucket, where
        # precision costs nothing.
        if ! python3 "$HERE/tga_dominant.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            --box 0.3,0.75,0.7,1.0 --min-share 0.6 --centre 0.3,0.75,0.7,1.0 \
            --quantise "$FLOOR_QUANTISE"; then
            report "the map's floor is not drawn, or not where it should be in df3_inmap.tga"
        fi
    elif [ "${DF3_SMOKE_LIGHTMAP:-0}" = "1" ]; then
        # The lightmap lane's whole point, in one number.
        #
        # The page is a flat 32 and the floor's shader draws the page and
        # nothing else, so what reaches the screen is the engine's own scaling
        # of a lightmap and nothing but. R_ColorShiftLightingBytes shifts left
        # by ( r_mapOverBrightBits - tr.overbrightBits ) and the shader then
        # multiplies by ( 1 << tr.overbrightBits ), so the two exponents cancel
        # and the light that leaves the lighting stage is 32 * 2^r_mapOverBright-
        # Bits out of 255: 32, 64, 128, 255 for the four settings. The default
        # here is 2, so 128 - and 128 out of 255 is 0.502 of full light, which
        # is what goes to tone() to become a level on the screen.
        #
        # An equality, not a range. This is the check that says the world is lit
        # by its lightmap rather than by a white texture standing in for one -
        # and the difference between those two is the difference between half
        # light and full light, which no tolerance worth having would swallow.
        LM_FLOOR="$( tone 0.50196,0.50196,0.50196 )"
        if ! python3 "$HERE/tga_has_colour.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$LM_FLOOR:100000" --tol 2; then
            report "the lightmapped floor is not at the brightness its page and \
r_mapOverBrightBits say it should be"
        fi
        if ! python3 "$HERE/tga_colour_where.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
            "$LM_FLOOR@0.3,0.75,0.7,1.0" --tol 2; then
            report "the lightmapped floor is not where the floor should be"
        fi
    fi
fi

# The external HDR lightmap, and its number is arrived at rather than adjusted to.
#
# The file is a flat 1.0. R_LoadLightmaps calls R_ColorShiftLightingFloats with
# overbrightBits FALSE, so the only scale applied is the 1/pi it is passed - the
# 2^(r_mapOverBrightBits - tr.overbrightBits) that the internal page gets is
# skipped entirely, which is why this lane's answer is not the other lane's. So
# 1.0 / pi = 0.31831, stored as a half float (0.318359, the nearest
# representable), and the floor's shader draws the lightmap and nothing else at
# an overbright multiplier of one. 0.318359 * 255 = 81.2.
#
# Predicted 81 before the lane was first run, and 81 is what came back.
if [ "${DF3_SMOKE_HDRLIGHTMAP:-0}" = "1" ]; then
    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        "$HDR_FLOOR_LEVEL:100000" --tol 2; then
        report "the floor lit by the external HDR lightmap is not at $HDR_FLOOR_LEVEL; \
the file is a flat 1.0 and the only scale on that path is the 1/pi the loader \
passes, so any other value means the decode, the half-float packing or the \
upload changed what the file said"
    fi

    if ! python3 "$HERE/tga_colour_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        "$HDR_FLOOR_LEVEL@0.3,0.75,0.7,1.0" --tol 2; then
        report "the floor lit by the external HDR lightmap is not where the floor \
should be"
    fi
fi

# A Ghoul2 model in a screen, wearing the materials baked into it.
#
# The model's own shader is pure blue and nothing else in the fixture draws
# blue, so the check is an equality on a colour rather than a judgement about a
# picture.
#
# WHAT IT WAS BUILT TO CATCH AND DOES NOT, which matters more than what it
# covers: the untextured lightsaber hilt. ui_shared wrote MINUS ONE into
# mCustomSkin to mean "no custom skin" and the renderer read -1 as "there is
# one", handing the default shader to every surface. The fixture model asked for
# no skin, which looked like the same branch, and it was not: putting the old
# renderer test back left the frame identical to the pixel. The path that writes
# the -1 after the model exists went with ui_shared; whether anything in the new
# interface can reach the same renderer branch is an open question and the hilt
# is still waiting on a fixture sabers.cfg.
#
# Two thousand pixels: the model fills a 240 by 240 box in a 640 by 480 space,
# which is a great deal more than that at any window size this bench uses, and
# far more than any stray blend could produce.
if [ "${DF3_SMOKE_MENUMODEL:-0}" = "1" ]; then
    require 'RmlUi: showing rml/df3_menumodel.rml'
    require 'inspector_rect: figure at'

    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" \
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
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" || true

    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_menumodel.tga" \
        "$( tone_light 1.58,1.58,1.58 ):2000"; then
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
    first="$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga"
    later="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tc_later.tga"
    later2="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tc_later2.tga"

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
    first="$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga"
    later="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tc_later.tga"
    later2="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tc_later2.tga"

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
    #
    # The cause was one token: gen_vert.tmpl handed DeformPosition
    # frag_tex_coord0, this shader's OUTPUT varying, a hundred lines before
    # anything wrote to it. Only bulge reads that argument, so only bulge was
    # affected, and it was affected completely - st.x scales the phase, so the
    # displacement was whatever the register held and the square left the frame.
    if ! python3 "$HERE/tga_colour_change.py" "$first" "$later" "$later2" \
            --tol 2 --differ "$( tone 0,204,102 ):20"; then
        report "deformVertexes bulge did not move the square it owns; the phase \
comes from the vertex's own texture coordinate, so a bulge that does nothing \
means the vertex shader is not being given one"
    fi
fi

# The physical map, written six ways, read off the roughness debug view.
#
# Six packings of the same three quantities in six channel orders, each carrying
# a DIFFERENT roughness, and each must come back as the exact byte the shader's
# arithmetic predicts. mix( 0.01, 1.0, v/255 ) * 255, rounded:
#
#   rmo    file R  20    ->  22
#   rmos   file R  60    ->  62
#   moxr   file A 100    -> 102
#   mosr   file A 140    -> 141
#   orm    file G 180    -> 181
#   orms   file G 220    -> 220
#
# Six different values rather than six identical ones and a control: six exact
# numbers cannot come out right by accident, and a renderer that ignored the
# texture would collapse all six onto one level. The control is built into the
# spread.
#
# Read off the DEBUG VIEW rather than the shaded picture, and the second reason
# is the important one. The first is that the debug view is the value itself, so
# the check is an equality against arithmetic rather than against a shade
# somebody picked. The second is that the shaded picture cannot be used at all
# right now: a physically-based WORLD surface comes out black on this renderer,
# which is a separate open defect written up at stage_smokephys in
# tools/ci/local.sh. Reading the texture rather than the lighting is what lets
# the six packings be checked while that stands.
#
# Twelve hundred pixels is about two thirds of a square, measured at 1936 to
# 1980.
if [ "${DF3_SMOKE_PHYS:-0}" = "1" ] && [ "${DF3_SMOKE_PHYS_VIEW:-3}" = "0" ]; then
    # THE SHADED PICTURE, which used to be black and is the defect this lane was
    # written around rather than for.
    #
    # A physically-based world surface came out rgb(0,0,0) on this renderer for
    # months, and five debug views appeared to contradict each other about why:
    # NL zero, ambient rgb(185,63,63), diffuse white, and the sum black. One of
    # them was lying. Fs is not zero when it reads black - it is NaN, which
    # writes to an unsigned normalised target as zero - and reflectance = Fd + Fs
    # carried the NaN into the first term of the lighting, where adding the
    # ambient term to it changed nothing. isnan(Fs) painted the squares pure red
    # on a probe and settled it in one run.
    #
    # The source was the reciprocal in V_SmithJointApprox, whose denominator goes
    # to zero on any surface facing away from the light. See the long note there.
    #
    # 51, 37, 37 is not a shade somebody liked: it is ambientColor times the
    # albedo, and the albedo here is white, so it is the ambient term itself.
    # THE ENGINE PRINTS THAT NUMBER in the same run, one line above the frame:
    #
    #   g2ent 0 ... light calc 0 ambient 19 5 5 directed 240 60 60
    #
    # and the frame, read in light, holds rgb(19, 5, 5) over a thousand pixels.
    # A check whose expected value is printed by the thing it is checking, in
    # the units it is asked in, is as close to arithmetic as this gets - and it
    # is what made the last change to this number a one-line edit instead of an
    # investigation.
    #
    # IT WAS 51 37 37, and the difference is exactly 32 in every channel. That
    # is r_entityMinLight, PBR-47: the flat eighth of full light that
    # R_SetupEntityLighting added to every entity in the frame under a condition
    # whose flag had been commented out of its own test. Its default is 0 now, so
    # the ambient here is what the map actually gives this surface and nothing
    # else. The engine's own line moved with it, which is the whole reason this
    # check reads a printed number rather than a chosen one.
    #
    # It used to say 185, 63, 63, and that number was right for a pipeline that
    # wrote unencoded linear bytes into a screenshot. It survived the change to
    # --light because --light converts what is IN the frame and not what the
    # check expects of it; the two have to be in the same units and were not.
    if ! python3 "$HERE/tga_grey_levels.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" --any --light |
        grep -q 'rgb(19, 5, 5) x[0-9]\{4,\}'; then
        report "the shaded physical surfaces are not ambient times albedo; \
black here means the NaN in the specular term is back - see the note above"
    fi
elif [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    if ! python3 "$HERE/tga_grey_levels.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        --light --expect 22:1200 --expect 62:1200 --expect 102:1200 \
        --expect 141:1200 --expect 181:1200 --expect 220:1200; then
        report "a physical map packing does not unpack to the value it carries; \
the level that is missing names the packing - see the table above this check"
    fi

    # THE SHADED PICTURE, which used to be black and is the defect this lane was
    # written around rather than for.
    #
    # A physically-based world surface came out rgb(0,0,0) on this renderer for
    # months, and five debug views appeared to contradict each other about why:
    # NL zero, ambient rgb(185,63,63), diffuse white, and the sum black. The
    # answer was that one of them was lying. Fs is not zero when it reads black -
    # it is NaN, which writes to an unsigned normalised target as zero - and
    # reflectance = Fd + Fs carried the NaN into the first term of the lighting,
    # where adding the ambient term to it changed nothing. isnan(Fs) painted the
    # squares pure red on a probe and settled it in one run.
    #
    # The source was the reciprocal in V_SmithJointApprox, whose denominator goes
    # to zero on any surface facing away from the light. See the long note there.
    #
    # 185, 63, 63 is not a shade somebody liked: it is ambientColor times the
    # albedo, measured on the term itself, and it is what the sum has to be when
    # NL is zero and the specular term is honestly zero rather than poisoned.

fi

# Blending, and the order surfaces are drawn in.
#
# Four squares in one frame: an opaque backdrop and three translucent ones in
# front of it, one per blendFunc. All four are grey, so the histogram of grey
# levels IS the four composites, and each of them is arithmetic:
#
#   backdrop   the constant colour, whatever byte the engine turns it into
#   add        dst + src           backdrop + a quarter
#   blend      src*a + dst*(1-a)   white at a quarter alpha over the backdrop
#   filter     dst * src           half the backdrop
#
# It is also a sorting check without being written as one, and that is worth
# saying: all three of those numbers are wrong if the backdrop is drawn AFTER
# the squares - they would blend against the sky and the floor instead, and the
# values would be nowhere near. A translucent surface that ends up in front of
# something it should be behind is the defect this lane exists to catch, and it
# shows up as a different number rather than as a shrug.
# What it measured, first time out, and every one of the four was predicted
# before the run rather than read off it:
#
#   backdrop   rgbGen const 0.4        0.4 * 255 = 102          102, 73862 px
#   add        102 + (0.25 * 255)      102 + 63  = 165          165,  4550 px
#   blend      255*a + 102*(1-a), a = 63/255     = 139.8        140,  4278 px
#   filter     102 * (127/255)                   =  50.8         51,  4620 px
#
# The floors below are about two thirds of the measured counts. These are static
# squares in a settled frame, so the count does not drift the way the map-prop
# lane's early shot did - but a floor is a floor and a surface that half
# disappears should fail rather than squeak through.
#
# What each failure means, which is the reason for gating the LEVEL and not just
# ALL OF THESE LEVELS ARE LIGHT, and --light is what keeps them the numbers the
# arithmetic above predicted. They were worked out on paper - a blend of two
# quantities is a quantity - and read off a screenshot at a time when the
# renderer wrote what it computed. A tone curve changes neither the blend nor
# the prediction; it changes where the answer lands on a screen. See tone.py.
#
# "something is there": a missing level is that blendFunc not being applied, and
# a level that is present at the wrong value is the blend being computed against
# the wrong thing - the sky or the floor instead of the backdrop, which is what
# a sorting defect looks like from here.
# RG-14: the vertex colour of a model, read back off the screen.
#
# Five levels, four of which the defect moves and in different directions. The
# table is in df3_smoke.shader beside the materials; in short, with the vertex
# colour supplied as ONE the squares read
#
#     89   the backdrop, rgbGen const 0.35
#    229   the control, rgbGen const 0.9 - the defect cannot touch this one
#    191   rgbGen vertex, three quarters of white
#     51   rgbGen oneMinusVertex, a fifth of full light added to black
#    178   alphaGen vertex under alphaFunc GE128, drawn at 0.7
#
# and with it supplied as ZERO they read 229, nothing (black, which this tool
# drops), 255 and 89. So the check cannot be satisfied by any single wrong
# answer: a frame that has gone dark loses 191 and 178, a frame that has gone
# bright loses 51, and a frame with no model in it loses the control as well.
#
# --light rather than levels on the screen, for the same reason the transparency
# lane uses it: every number above is a quantity of light that arithmetic
# predicted before the frame was taken, and it stays predictable if a tone curve
# later moves where that light lands.
#
# The floors are an eighth of the area each square covers - a half-11 square at
# y 180 is about 8700 pixels at 1280x720 - because the question is whether the
# square is THERE, not how much of it the player model is standing in front of.
# The transparency lane, whose squares are in the same place, keeps its floor at
# about a sixth for the same reason.
if [ "${DF3_SMOKE_VERTCOLOR:-0}" = "1" ]; then
    vc_shot="$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga"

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
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga" \
        --light --expect 102:40000 --expect 165:3000 \
        --expect 140:3000 --expect 51:3000; then
        report "a blended surface is not the colour the blend arithmetic says \
it should be; see the table above this check in smoke_headless.sh for which \
level belongs to which blendFunc"
    fi
fi

# Soft particles: three squares, three fade factors, three numbers.
#
# See the fixture for the arithmetic. In short, white at a quarter alpha over a
# 0.4 backdrop is 0.4 + 0.15 * k where k is the fade, so the three squares at
# 96, 48 and 32 units in front of the backdrop must read 140, 130 and 121 with
# a scale of 64 - and all three must read 140 with the scale at zero.
#
# TRUNCATED, not rounded. 0.15 * 0.75 over 0.4 is 130.69 out of 255 and the
# engine writes 130; predicting 131 is how this check failed the first time it
# was run, and the same arithmetic explains 140 from 140.25 and 121 from 121.4.
#
# BOTH halves are asserted, and the off half is not a formality. A lane whose
# two sides agree proves nothing about the feature and everything about the
# lever, and this bench has already spent a session on a lever that turned out
# not to be connected to anything. If the off shot does not show three squares
# at one level, the fixture is wrong and the on shot means nothing.
if [ "${DF3_SMOKE_SOFTPARTICLES:-0}" = "1" ]; then
    off="$RUN/home/$HOME_DATA_NAME/screenshots/df3_soft_off.tga"
    on="$RUN/home/$HOME_DATA_NAME/screenshots/df3_soft_on.tga"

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
        #
        # These three levels are MEASURED, not predicted, and that is the honest
        # part. The far fade above depends only on the GAP between two surfaces,
        # so it does not care where the camera is; the near fade depends on the
        # absolute distance from the eye, and in single player the eye sits
        # behind the player at a distance that is nowhere in the map file. Read
        # back out of the picture it is about 73 units, which is a sensible
        # third-person camera and is exactly why this is measured: a number
        # derived on paper here would be asserting where I guessed the camera
        # was.
        #
        # What is asserted rather than merely recorded: three DIFFERENT levels,
        # in the order the distances are in, and none of them 140. The near fade
        # not running leaves all three at 140, and reading the wrong quantity
        # does not land on three separated numbers by accident.
        near="$RUN/home/$HOME_DATA_NAME/screenshots/df3_soft_near.tga"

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
#
# The two questions are asked in this order on purpose. If the third shot has
# gone wrong - no lamp, wrong path, camera somewhere else - then the first
# question is being asked about a frame with nothing in it, and answering it
# "identical" is worse than not asking: it is a green lane over a feature that
# was never exercised. So the control is checked FIRST, and its failure says so
# rather than letting the zero stand.
#
# No threshold on the equality. Every other frame comparison in this file allows
# a few levels because it is measuring how big a difference is; this one is
# measuring whether a difference exists at all. A fragment that reads the wrong
# cluster loses a light it should have had or gains one it should not, and
# either way its colour moves - so one differing pixel is the defect, and a
# tolerance is a way of not seeing it.
if [ "${DF3_SMOKE_CLUSTER:-0}" = "1" ]; then
    CL_SHOTS="$RUN/home/$HOME_DATA_NAME/screenshots"
    cl_off="$CL_SHOTS/df3_cluster_off.tga"
    cl_on="$CL_SHOTS/df3_cluster_on.tga"
    cl_dark="$CL_SHOTS/df3_cluster_dark.tga"

    if [ ! -f "$cl_off" ] || [ ! -f "$cl_on" ] || [ ! -f "$cl_dark" ]; then
        report "the clustered-light scene was not photographed three times, so \
nothing here was checked"
    else
        # THE CONTROL. The lamp lights a large part of the frame, so the two
        # frames above are frames of a lit room and not of an unlit one.
        #
        # The floor is a tenth of white and the lamp is three times white at a
        # radius of 320, so what it reaches moves by tens of levels - a
        # threshold of 8 counts the lit floor and not the dither at its edge.
        # Twenty thousand pixels is well under what a run measures and well over
        # anything a stray highlight could account for.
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
fi

# THE FRAME PROFILE, READ BACK OUT OF THE LOG IT PRINTED.
#
# gpu is asserted to be above nought and read once a frame, and NOT asserted to
# be smaller than frame. It is the card's own clock over one submission, and
# with two frames in flight a submission can outlast the processor frame that
# recorded it - so "the part cannot exceed the whole" is not true of this one
# and asserting it would make the lane flake on a machine that is genuinely
# GPU-bound. On this bench the card is lavapipe and gpu comes back within half a
# millisecond of present, which is what being GPU-bound looks like and is the
# distinction the whole zone exists to draw.
#
# What is being checked is not that the engine is fast - the fixture is a room
# with a floor in it and says nothing about a real map - but that the numbers
# came from a running game. A profiler wired to the wrong place, or reading a
# clock with no resolution, prints a well-formed table of zeroes, and so does a
# genuinely fast engine. See tools/verify/profile_table.py for the four
# questions that separate them.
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
    #
    # AND THE gpu/ ROWS, which are the card's clock around one PASS rather than
    # around the whole submission. What they are asked is not a size - the
    # fixture is a room with a floor in it - but that the card's time is
    # ATTRIBUTED: a pool whose queries collide, or a pass whose begin and end
    # land in different slots, prints zeroes or prints one pass's time under
    # another's name, and both look like a table.
    #
    # gpu/ao is entered TWICE per frame and that is the structural claim in this
    # line: the occlusion term and the blur of it are two passes, and a zone
    # that counted them as one would still print a plausible duration.
    #
    # gpu/shadow and gpu/bloom are NOT asked for: neither runs on this fixture, and
    # requiring them would make the lane a list of things the test map happens
    # to draw.
    #
    # MEASURED ON THIS BENCH, and the numbers are the reason the split was worth
    # building - and the reason the first set of instrumentation points was
    # wrong:
    #
    #                     first pass    with post-blend instrumented
    #     gpu               283.9              288.4
    #     gpu/main           76.3               72.6   (1 entry)
    #     gpu/ao             59.3               58.1   (2 - the term and its blur)
    #     gpu/post           16.2              117.5   (3)
    #     attributed          53%                86%
    #
    # The first column has nearly half the card's time in no named pass at all;
    # the second is the same run with vk_begin_post_blend_render_pass timed as
    # well. One number for the whole submission could never have said either.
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
#
# The pool is TILTED - two units off the floor at the near edge, sixty-four at
# the far one - and its bottom has STRIPES on it. Both are load-bearing. A body
# at constant depth has one absorption value across the whole of it and no shore
# at all; and a featureless bottom cannot show refraction, because bending where
# a sample is taken from lands on the same colour when everything around it is
# that colour. Each of those is the fixture sharing the defect with the thing it
# is meant to measure, which is the failure this bench keeps finding in itself.
#
# The tilt also puts one code path under the lane that would otherwise never
# run: every water face anyone has built is horizontal, the shader builds its
# wave frame against the surface's own normal precisely so it does not stop
# working when one is not, and a horizontal fixture cannot tell those apart.
#
# What is asserted is DIFFERENCES, each between two frames that agree about
# everything except one cvar, and each located rather than counted:
#
#   off  -> flat       absorption          88k pixels
#   flat -> wave       the wave field      18k
#   wave -> foam       the shore band      13k
#   straight -> foam   refraction           4k
#   dark -> foam       the caustic web
#
# Rain: a number and a picture, and neither on its own would do.
#
# The number comes from r_we stats and answers "did the system run": how many
# clouds exist, how many particles are alive, how many were drawn on the last
# frame. The picture answers "did any of it reach the screen", which is a
# different question - particles can be drawn behind the camera, at zero alpha,
# or with a pipeline that never binds.
#
# And the third shot, after r_we clear, is the control. Without it the pair says
# only that the frame changed between two moments of an animated scene; with it,
# the frame has to come BACK to something close to the dry one.
if [ "${DF3_SMOKE_WEATHER:-0}" = "1" ]; then
    dry="$RUN/home/$HOME_DATA_NAME/screenshots/df3_weather_dry.tga"
    rain="$RUN/home/$HOME_DATA_NAME/screenshots/df3_weather_rain.tga"
    stopped="$RUN/home/$HOME_DATA_NAME/screenshots/df3_weather_stopped.tga"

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
    toff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tone_off.tga"
    thable="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tone_hable.tga"
    taces="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tone_aces.tga"
    tauto="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tone_auto.tga"
    tautohigh="$RUN/home/$HOME_DATA_NAME/screenshots/df3_tone_autohigh.tga"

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
        #
        # IN LIGHT, AND THIS ONE HAS TO BE. A tone curve is a change in light by
        # definition, and at the top of the range it is a change in light that
        # is almost invisible in levels: the fixture's floor goes from 255
        # without a curve to 232 under ACES - twenty-three levels - and the
        # 0.75 grey goes from 225 to 223, which is two. Against the tool's
        # forty-level default that whole frame counted as ZERO pixels changed,
        # and the lane reported "nothing was drawn" about a curve that was
        # working perfectly. It is the same trap this tool's own docstring
        # records for the crosshair, one curve later. In light the same two
        # frames differ in 259126 pixels.
        for shot in "$thable" "$taces"; do
            if ! python3 "$HERE/tga_diff_where.py" "$toff" "$shot" 0.0,0.0,1.0,1.0 20000 2000000 --light; then
                report "$(basename "$shot") does not differ from the uncurved frame"
            fi
        done

        # The exposure follows the scene, and it follows it in both directions.
        #
        # This room is white, so at middle grey the exposure is pulled down hard
        # and the frame comes out much darker than at a fixed one. That alone
        # would also be true of an exposure that always returned its lower
        # clamp, so the second shot asks for an average of 0.9 - which this
        # scene nearly reaches - and the frame has to come back brighter than
        # the first. A constant satisfies one of those and cannot satisfy both.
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
#
# The corner box is a fraction of the frame rather than a pixel count, because
# the debug view is a fifth of the SHORTER side and this file does not fix the
# window shape. 0.02..0.10 across and 0.02..0.15 down is inside that square on
# both 4:3 and 16:9, with a margin at the edges so nothing here depends on where
# exactly the box ends.
#
# What is deliberately NOT used as the reference is r_shadowMap 0. With the fill
# off nothing writes the map, so it holds whatever the last fill left - the debug
# view then shows a stale picture, which is correct behaviour for a debug view
# and useless as an A side.
if [ "${DF3_SMOKE_SHADOWMAP:-0}" = "1" ]; then
    smplain="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowmap_plain.tga"
    smnear="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowmap_near.tga"
    smfar="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowmap_far.tga"
    # ONE TILE of the atlas, and specifically the last one.
    #
    # The corner shows six faces now, three across and two down, and this light
    # hangs straight above a floor - so everything it can see is below it and
    # lands on face five, the one looking down. The other five are the clear
    # value. A box over the whole atlas would average one sixth of a picture
    # against five sixths of a constant and cut the signal to nothing.
    #
    # That five of six faces are empty here is not a defect: this light hangs
    # above a room whose contents are all below it, and one ninety-degree face
    # holds all of them. The frame further down, with the light at floor level,
    # is the one that fills five.
    smbox="0.14,0.13,0.19,0.19"

    # First, that there was a light at all. A run with no dynamic light in it
    # fills nothing, and every check below would be reading an empty map. This
    # is also the check on the FIXTURE: the default room's floor is
    # "map $whiteimage", which FindLightingStage skips, so a room built the
    # usual way cannot be lit and this lane would measure nothing.
    # BEFORE THAT, THAT THERE WAS ANYTHING TO FILL IT WITH.
    #
    # The line above is the BACK END saying it ran. This one is the FRONT END
    # saying what it collected, and they are separate on purpose: for eight days
    # the fill "ran" on every frame and drew nothing, because the caster list it
    # walks was never built. A frame with no shadow in it cannot tell "nothing
    # was collected" from "the pass never ran" from "it ran and this light has
    # nothing in front of it", and those are three defects in three files.
    #
    # The count is asked for rather than the line, because zero casters is
    # exactly what the defect produced and the line was there for it.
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
    sz1024="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowsize_1024.tga"
    sz512="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowsize_512.tga"
    szback="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowsize_back.tga"

    require 'Vulkan: shadow map 1536x3072 (18 tiles of 512 for 2 light(s) and 1 sun block(s))'

    # AND THE CLAMP, which is new with the rung and not a tidy-up beside it.
    #
    # r_shadowMapSize went straight into the image size with nothing between,
    # so this asked for an atlas of 299997 by 199998. It was unreachable while
    # the cvar was latched - the value could only be set before the renderer
    # existed and the archive only ever held 1024 - and un-latching it is
    # exactly what makes a number typed at the console reach vkCreateImage.
    #
    # The ceiling itself is not named here: it is the device's texture limit
    # divided by three, so it is 5461 on this bench and something else on the
    # next machine. What is asserted is that the ask was refused and said so.
    # AND THE CEILING WAS WORKED OUT, which is as much as this bench can ask.
    #
    # r_shadowMapSize is registered with Cvar_CheckRange 256..4096, so a number
    # typed at the console never reaches either end of the clamp in
    # vk_set_shadowmap on a device whose own ceiling is higher than 4096 - and
    # this bench's is 5461. The clamp exists for a device with
    # maxImageDimension2D below 12288, where the 4096 the menu offers is more
    # than the device will make; there is no such device here and writing a
    # check that pretends otherwise would be writing a check that cannot fail.
    #
    # What IS assertable is that the number was computed and said out loud.
    # Delete the clamp and this line goes with it.
    require 'this device allows tiles from 64 to'

    szstill="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowsize_still.tga"

    if [ ! -f "$sz1024" ] || [ ! -f "$sz512" ] || [ ! -f "$szback" ] \
            || [ ! -f "$szstill" ]; then
        report "the shadow map was not photographed at two sizes and back, so the size \
rung was not measured"
    else
        # THE CONTROL FIRST, so the number the return is measured against is on
        # the same page as the return - and so that --min-run 2 below is a
        # measurement rather than a hope.
        #
        # Measured on this bench: two frames of the same room, sixty frames
        # apart, with nothing touched between them, differ in SIXTEEN pixels at
        # a step of one. All sixteen are isolated - no two of them share a row -
        # and they sit on the edges of the ceiling and the far wall, which is
        # the tiled multithreaded rasteriser resolving a pixel that lands on a
        # polygon edge one way and then the other. Bench-Blind-Spots calls this
        # spot 1n and it has already cost two lanes their frame gate.
        #
        # --min-run 2 drops a differing pixel with no differing neighbour beside
        # it, which is the shape of every one of those sixteen and the shape of
        # none of the 1637 the size change moves. With it the control and the
        # return both come back IDENTICAL rather than tolerated, which is the
        # difference between a check and a budget.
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
    slotnone="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowslot_none.tga"
    slotempty="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowslot_empty.tga"
    lightsone="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowlights_one.tga"
    lightstwo="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowlights_two.tga"

    if [ ! -f "$slotnone" ] || [ ! -f "$slotempty" ] || [ ! -f "$lightsone" ] \
            || [ ! -f "$lightstwo" ]; then
        report "the atlas was not photographed at two slot counts, so how many lights \
it holds was not measured"
    else
        # A SLOT NOBODY WROTE IS NOT DRAWN AT ALL.
        #
        # This fixture has one light, so the second slot holds the clear value
        # and nothing else. The view has to decline rather than draw it: an
        # empty grid and a full one are different pictures, but "the second
        # light has no shadow" and "there is no second light" are different
        # ANSWERS, and a corner that appears for both cannot tell them apart.
        #
        # So the claim is that the frame is the frame with the corner OFF, to
        # the pixel - which is what makes this a check on the guard rather than
        # on the contents of the atlas.
        if ! python3 "$HERE/tga_diff_where.py" "$slotempty" "$slotnone" \
                0.0,0.0,1.0,1.0 --same --threshold 1 --min-run 2; then
            report "the debug view drew something for an atlas slot nothing was written \
to: the corner is being read by offset without regard to what is in it, so an \
empty slot and a filled one look alike"
        fi

        # AND HOW MANY SLOTS EXIST IS NOT VISIBLE WHEN ONE IS USED.
        #
        # One light in the room, so an atlas built for one and an atlas built
        # for two hold the same six tiles of depth and have to draw the same
        # frame - corner and floor alike. A difference here means the sampling
        # is reading the GRID rather than its own slot: the tile row and the
        # scale down the image both move when the grid grows, and getting
        # either wrong shifts every lookup by half a face.
        #
        # Same instrument and same tolerance as the size rung above, and for
        # the same reason: sixteen isolated pixels are the rasteriser, and
        # --min-run 2 drops exactly those.
        if ! python3 "$HERE/tga_diff_where.py" "$lightsone" "$lightstwo" \
                0.0,0.0,1.0,1.0 --same --threshold 1 --min-run 2; then
            report "an atlas built for one light and an atlas built for two do not draw \
the same room when only one light is in it: the lookup is reading the grid rather \
than its own slot"
        fi
    fi

    # THE CASTER OFF SCREEN, which is SHD-09 in one number.
    #
    # Same room, same light, same shadow - and the camera dropped to four units
    # above the floor, from where the canopy is fifty-eight degrees up and out
    # of the frustum while the floor it shadows is still in the middle of the
    # frame. What is left at exactly (30,30,30) is the part of the floor the
    # canopy shadows: the base pass and nothing else.
    #
    # Mutation tested by putting the pass back on dl->head: the colour is not in
    # the picture AT ALL, zero pixels against thirteen thousand. Which is also
    # the proof that the canopy really is off screen - the canopy wears the same
    # rgbGen const 0.12 and would have shown up in both frames otherwise.
    smoff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_offscreen.tga"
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
    #
    # The debug corner is the atlas laid out three tiles across and two down, so
    # a box on each tile says whether that face was drawn into. Tile four - the
    # one looking straight up - is the reference in both frames, because nothing
    # in this room is above the light in either arrangement and an empty tile is
    # the clear value exactly.
    #
    # Two frames, and the pair is the whole argument. With the light up at 250
    # everything the room contains is below it, inside one ninety-degree face:
    # five tiles read 29.1 and the sixth reads 118.4. With the light twenty units
    # off the floor the same floor runs out past eighty degrees in every
    # direction: FIVE tiles fill. A single face could not produce the second
    # picture, and the first is what says the second is not an accident.
    #
    # The boxes are fractions of a frame that is 1280x720; this lane does not run
    # at any other size. Written out one per tile rather than computed, because a
    # loop over six of them would need the grid in two places.
    smlow="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowmap_low.tga"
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
    #
    # Four numbers, and they fail separately. Two of them are inside ONE frame -
    # the patch under the canopy against a patch of floor beside it - because a
    # difference between two boxes in one frame cannot be satisfied by anything
    # that changed the whole picture. The other two are the same two boxes
    # between the frames with sampling off and on, and the CONTROL one is the
    # strongest check here: switching shadows on has to leave the lit floor
    # exactly where it was.
    smoff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_off.tga"
    smon="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadowmap_plain.tga"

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
        # The shadow, in one frame. Measured 146 apart; the floor's own base pass
        # is rgbGen const 0.12, which is 30.6, and the shadowed box came back at
        # 30.58 - the light contributes nothing there, which is what a hard
        # shadow test means before PCF softens it.
        if ! python3 "$HERE/tga_box_delta.py" "$smon" "$shadowbox" "$litbox" l \
            --light --min 100; then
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
        # dark when sampling is switched on. Measured 164.7 darker.
        if ! python3 "$HERE/tga_mean_delta.py" "$smoff" "$smon" "$shadowbox" l \
            --light --min 100; then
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
    #
    # The lamp reaches a thousand units and the floor it lights is six hundred
    # away, which is where the two curves differ most: the straight one keeps
    # 1 - d^2/r^2 of the light and the inverse square keeps about a twentieth of
    # that. Measured on this fixture: the lit box is 255.0 under the first and
    # 31.0 under the second.
    #
    # A floor rather than a ceiling on the difference, because what is being
    # asked is that the mode reaches the shader at all. How much darker it
    # SHOULD be is a matter for the eye and for a retail map - see PBR-23.
    fline="$RUN/home/$HOME_DATA_NAME/screenshots/df3_falloff_line.tga"
    fsquare="$RUN/home/$HOME_DATA_NAME/screenshots/df3_falloff_square.tga"

    if [ ! -f "$fline" ] || [ ! -f "$fsquare" ]; then
        report "the two falloff curves were not photographed, so nothing here \
says which one the shader used"
    elif ! python3 "$HERE/tga_mean_delta.py" "$fline" "$fsquare" \
            "$litbox" l --light --min 100; then
        report "the inverse-square falloff lit the floor as brightly as the \
straight line did, so r_dlightFalloff is not reaching the shader"
    fi

    # The edge: a ladder of three, because a filter has a DIRECTION and a
    # difference on its own does not.
    #
    # What is counted is the pixels that are neither shadow nor floor. A shadow
    # with a hard edge and one with a filtered edge have the same two colours in
    # the same two places and nearly the same mean; the whole difference is the
    # handful of values in between, which no count-of-a-colour can see. Hence
    # tga_box_spread.py, and hence the band 45..150: the shadow is 30 and the
    # floor beside it is 190 or more, so nothing that is genuinely one or the
    # other lands inside.
    #
    # The middle rung is the DEFAULT, which is the point - the lane measures
    # what ships, with a hard edge as the reference below it and a wide filter
    # above it. Measured 0.0000, 0.0075, 0.0297.
    #
    # These numbers have moved twice and both moves were the light rather than
    # the filter. They were 0.0154, 0.0262 and 0.0574 while a dynamic light was
    # multiplied by its own radius over twenty-five - a lamp forty-one times
    # white, which saturates the floor and leaves an edge with no gradient in
    # it. They are what they are now because that multiplier is gone and the
    # lamp is three times white instead, chosen so this fixture's tenth-albedo
    # floor lands at 200 rather than at the ceiling.
    #
    # The shape is what the ladder asserts and the shape is unchanged: nothing
    # at all with the filter off, and each rung several times the one below it.
    smhard="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_hard.tga"
    smsoft="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_soft.tga"
    edgebox="0.35,0.70,0.85,0.95"

    if [ ! -f "$smhard" ] || [ ! -f "$smsoft" ]; then
        report "the shadow edge was not photographed at three filter widths"
    else
        # Not zero: the frame is multisampled and the edge is not axis-aligned,
        # so there is always a thin line of blend along it. What matters is that
        # it stays thin.
        #
        # 0.004 AND NOT 0.002, and the reason is not known - said so rather than
        # dressed up. Measured 21 September on every tree from 9fd13872 to
        # 171036d7: 304 pixels, 0.0026, deterministic. The whole ladder moved up
        # together since the numbers above were written (0.0000, 0.0075, 0.0297
        # on 28 August; 0.0026, 0.0103, 0.0328 now) and kept its shape, which
        # reads as the light changing again rather than the filter. The commit
        # that moved it was not looked for; the owner chose the bar over the
        # bisect. 0.004 is the floor the default rung below is held to, so the
        # hard edge still has to be thinner than the thinnest filtered one.
        if ! python3 "$HERE/tga_box_spread.py" "$smhard" "$edgebox" l 45 150 \
            --light --max 0.004; then
            report "with r_shadowMapPCF 0 the shadow edge is already soft, so the filter \
below has nothing to add and the ladder proves nothing"
        fi

        if ! python3 "$HERE/tga_box_spread.py" "$smon" "$edgebox" l 45 150 \
            --light --min 0.004 --max 0.015; then
            report "the default filter width did not soften the shadow edge, or softened \
the whole frame"
        fi

        if ! python3 "$HERE/tga_box_spread.py" "$smsoft" "$edgebox" l 45 150 --light --min 0.020; then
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
    smacne="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_acne.tga"
    smoffset="$RUN/home/$HOME_DATA_NAME/screenshots/df3_shadow_offset.tga"

    if [ ! -f "$smacne" ] || [ ! -f "$smoffset" ]; then
        report "the self-shadowing pair was not photographed"
    else
        # Its own box, and its own light. The pair above is lit from straight
        # overhead, which is the ONE arrangement in which self-shadowing cannot
        # happen: the floor is exactly perpendicular to the face axis, every
        # point inside a texel has the same depth, and there is nothing for the
        # quantisation to get wrong. So these two shots tilt the light down to a
        # grazing angle first, and put it back afterwards.
        #
        # That had to be found out: the overhead pair DID produce acne while the
        # map was a single face pointed at the camera, and stopped when six
        # axis-aligned faces replaced it. Same fixture, same numbers, different
        # answer - which is the sort of thing that reads as a lane going stale
        # rather than as the feature getting better.
        acnebox="0.05,0.72,0.33,0.94"

        # Measured 0.9526 of the box gone dark.
        if ! python3 "$HERE/tga_box_spread.py" "$smacne" "$acnebox" l 0 100 \
            --light --min 0.30; then
            report "with the bias and the normal offset both at zero the lit floor is \
still clean, so this fixture cannot produce self-shadowing and the check below \
would pass whatever the offset did"
        fi

        # And measured 0.0000 with the offset alone - the bias is still zero in
        # that frame, so what cleaned it up is the offset and nothing else.
        if ! python3 "$HERE/tga_box_spread.py" "$smoffset" "$acnebox" l 0 100 \
            --light --max 0.02; then
            report "the normal offset did not clear the self-shadowing"
        fi
    fi
fi

# The light volume: recognised, drawn, and dropped when told.
#
# Three claims, and they are three because two of them can be true while the
# third is not. The log line says the classifier found the material - that is
# the half a picture cannot show, because a map with no beams and a classifier
# that has stopped working produce the same frame. The colour says it was
# actually drawn and drawn additively. The difference between the two frames
# says the cvar dropped it and dropped nothing else.
if [ "${DF3_SMOKE_LIGHTVOLUME:-0}" = "1" ]; then
    on="$RUN/home/$HOME_DATA_NAME/screenshots/df3_beam_on.tga"
    off="$RUN/home/$HOME_DATA_NAME/screenshots/df3_beam_off.tga"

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
        #
        # This used to be arithmetic in eight-bit gamma space: rgbGen const
        # ( 0.55 0.55 0.15 ) is (140, 140, 38), added to a dark band of 16
        # gives (156, 156, 54), and the lane asked for that exact colour in the
        # frame with the volume on and for exactly 16 in the frame with it off.
        #
        # The sum was only ever true of a renderer that added in the space its
        # textures were stored in. In linear light the same two quantities add
        # to a different eight-bit number, and there is no reason to write that
        # number down either - the next change to the curve moves it again.
        #
        # The claim the lane is making is "the beam is drawn, and it is drawn
        # ADDITIVELY over the floor rather than replacing it", and a difference
        # says that without naming a level: the same box is brighter with the
        # volume on than with it off, and the box is where the beam is. The
        # green channel, because the beam is yellow and the floor's dark band is
        # neutral, so green carries the whole of the beam and none of the
        # stripe pattern.
        #
        # Measured on this build: the box goes from 193 to 233, brighter by 40.
        # Both bounds, because a bound in one direction is satisfied by any
        # large enough change - ten is far above the one or two a resampling
        # wobble gives, and a hundred and twenty would mean the beam had stopped
        # being additive and started replacing the floor.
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
    if [ "$COM_GAME" = "outcast" ]; then
        require 'inspector_text: title says "Dark Forces III: Jedi Outcast"'
        require 'inspector_text: map_kejim_post says "New game"'
        require 'inspector_text: no element "map_yavin1"'

        # AND NO CHARACTER ROW. Outcast has no character customisation at all -
        # its g_char_* settings are not even registered - so a screen offering
        # one would be a door onto four empty lists.
        require 'inspector_text: no element "goto_character"'
    else
        require 'inspector_text: title says "Dark Forces: Jedi Academy"'
        require 'inspector_text: map_yavin1 says "New game"'
        require 'inspector_text: no element "map_kejim_post"'
        require 'inspector_text: goto_character says "Character"'
    fi
fi

# THE SCREEN BETWEEN ASKING FOR A LEVEL AND THE LEVEL BEING THERE.
#
# In every lane, not behind a switch of its own, because every lane loads a map
# and therefore passes through it - and because what it costs to check is two
# lines of log.
#
# NOT PHOTOGRAPHED, and that is the honest way round rather than a compromise.
# In single player the connection is to a server in the same process: the whole
# of CA_CONNECTING through CA_CONNECTED is over in a handful of frames, and a
# screenshot of it is a screenshot of whichever frame the scheduler happened to
# hand out. What is deterministic is that the document loaded and was shown.
#
# WHERE THERE ARE DOCUMENTS TO SHOW. The manifest lanes are about an install that
# received only some of what the build ships, and base/rml is one of the things
# they leave out - so the screen falls through to the old interface, exactly as
# it is meant to on an install like that. Requiring it there would be requiring
# an install to be complete in a lane whose whole subject is one that is not.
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

    # AND THE DATA CROSSED. The line names the page and four counts, and the
    # counts are the claim - a screen that loaded, laid out and showed nothing
    # is a screen with four zeroes, and it looks exactly like a working one in
    # a photograph of an empty fixture.
    #
    # WEAPONS AND ITEMS, not objectives: this fixture has no campaign, so it has
    # no objectives at all and never will. What "give all" hands out is weapons
    # and inventory, and those are what can be counted here.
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
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_datapad.tga" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_datapad_weapons.tga" \
            0.0,0.0,1.0,1.0 400 0; then
        report "the weapons page draws the same picture as the objectives page, \
so the tab changed what the client thinks it is showing and not what is on screen"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_datapad_weapons.tga" \
            "$RUN/home/$HOME_DATA_NAME/screenshots/df3_datapad_inv.tga" \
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
    #
    # Not a width. The rows wrap, so a label too long for one does not overflow
    # its box - it grows a second line, gets taller, and pushes every row below
    # it down the screen. The measurement is therefore a HEIGHT, and it is taken
    # against a row in the same frame that nobody has touched, so that nothing
    # about fonts or scaling has to be assumed.
    #
    # MEASURED, NOT ASSERTED. This used to say "sixteen fits, seventeen wraps",
    # and a written-down answer is a thing to maintain: the row grew a switch,
    # the label lost a trailing space, and that number moved twice in one day
    # while the lane reported each move as a defect. Three lengths are laid out
    # instead and the longest that still fits is what comes out.
    #
    # All four rows are TOGGLES, including the untouched one, because a switch
    # is taller than a line of text - so a stepper compared against a toggle
    # measures the control rather than the label.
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
    # Retail text, read from a .sp file and not replaced by anything.
    #
    # This is the half that a lane written around the override alone cannot see,
    # and it is the half that matters most: it is the only copy of Outcast's
    # English anyone owns.
    require 'string DF3_TEST_FROM_SP: "this line comes from the sp file" from sp'

    # THE ORDER, which is the whole mechanism of translating a game whose own
    # file format has no slot for the language.
    #
    # Both halves in one line: the text is the .str file's, AND the engine knows
    # a .sp entry was there to be replaced. Loading the two in the other order
    # gives the .sp text and fails on the words; deleting the .sp reader gives
    # the same words and fails on the source, which would read as "stringed".
    require 'string DF3_TEST_OVERRIDDEN: "the str file says this" from str'

    # A .str entry with no .sp behind it. Present so that "from str" above is a
    # statement about an override rather than about the file extension.
    require 'string DF3_TEST_ONLY_IN_STR: "this line exists only in the str file" from stringed'

    # And a key that is in neither, because SE_GetString answers a missing entry
    # with the key itself - which prints as a perfectly good string and would
    # make every check above satisfiable by a table that is completely empty.
    require 'string DF3_TEST_NOT_ANYWHERE: not in the table'
fi

if [ "${DF3_SMOKE_WATERFALL:-0}" = "1" ]; then
    foff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_off.tga"
    fsa="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_still_a.tga"
    fsb="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_still_b.tga"
    fra="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_run_a.tga"
    frb="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_run_b.tga"
    ffo="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fall_foam.tga"

    # The map's own account first. A falling surface carries no water contents -
    # that is the whole reason it needed a word - so if the word stopped being
    # read, this line is the only thing between the lane and a silent pass on a
    # frame that looks like water because the material under it is blue.
    # Two shapes of the same claim, because there are two ways a fall is known.
    #
    # With df3Liquid the material says it, and the surface has no water contents
    # at all - which is retail's textures/yavin/waterfall. Without it the
    # material is an ordinary water surface and the RENDERER says it, from the
    # normal - which is retail's textures/common/Water_Yavin2, the one on yavin1.
    # The second is why this line has a shape at all: the lane that only ran the
    # first stayed green with the geometric half deleted.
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
        #
        # Not the whole fall, and the reason is worth keeping: above the horizon
        # the only thing behind this surface is the clear colour, and a flat
        # background refracts into itself. Mapped the difference between two
        # running frames and every changed pixel was between 0.67 and 0.82 of the
        # frame - the band where the stripes are. A box over the top half of the
        # same surface would measure water against nothing and report that it had
        # stopped.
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
        # is the clock and not the flow - which is exactly the mistake the still
        # water lane made once and passed with the effect switched off in both
        # frames.
        # Bounded rather than identical, for the reason written beside the foam
        # check: two frames of this scene differ by one level over thousands of
        # pixels whatever is drawn, because the auto-exposure adapts in real
        # milliseconds. An equality here passed in isolation and failed under a
        # full run, which is the worst kind of check - it does not report a
        # defect, it reports how busy the machine was.
        #
        # Still a control. The thing it has to exclude is a surface animating on
        # the clock, and that moves thousands of pixels by tens of levels.
        if ! python3 "$HERE/tga_diff_where.py" "$fsa" "$fsb" "0.0,0.0,1.0,1.0" 0 200 --threshold 12; then
            report "with r_liquidWaveSpeed 0 two frames of the fall differ, so something in this picture moves on its own and the flow measurement below cannot mean what it says"
        fi

        # And it travels. Same two moments, field running.
        if ! python3 "$HERE/tga_diff_where.py" "$fra" "$frb" "$fall_box" 3000 200000 --only-inside; then
            report "with r_liquidWaveSpeed 1 the fall does not change between two frames thirty apart, so the water is standing still on the face"
        fi

        # And it is the FALL branch drawing it, not the still one.
        #
        # See the note beside df3_fall_foam. With shore froth turned up to four
        # thousand the still branch has nothing in the fixture thicker than its
        # own threshold and paints the face white; the fall branch has no
        # thickness at all and does not change. So the frame with foam turned up
        # has to be the same picture as the frame without it.
        # A COUNT WITH A CEILING, not an equality, and the reason is measured:
        # two frames of this scene taken at different moments differ by one level
        # over about nine thousand pixels whatever is drawn on them. That is the
        # auto-exposure settling - it adapts in real milliseconds and the frames
        # either side of the running pair are not equally bright - and demanding
        # an identical picture across it fails on a build with nothing wrong.
        #
        # The mutation this has to catch is not subtle: the still branch paints
        # the whole face white, which is tens of thousands of pixels moving by
        # more than a hundred levels. A ceiling of a thousand pixels at a
        # threshold of twelve sits between the two by three orders of magnitude.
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
    loff="$RUN/home/$HOME_DATA_NAME/screenshots/df3_layers_off.tga"
    lon="$RUN/home/$HOME_DATA_NAME/screenshots/df3_layers_on.tga"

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
        #
        # The material's third stage is full white added on top. With the liquid
        # path off it runs, and every pixel of the pool comes out at 255 whatever
        # is underneath - so a box inside the pool has nothing between 20 and 250
        # in it at all. With the path on and the decorative stages dropped, the
        # same box is the water: refraction, depth attenuation and foam, all of
        # it in the middle of the range.
        #
        # Two bounds rather than one. "Some pixels in the middle" is satisfied by
        # a pool that has half dissolved, and "none in the middle" is satisfied by
        # a frame that is black.
        # Measured on this fixture: 0.008 of the box in the middle with the
        # liquid path off, 0.964 with it on. The bounds below are 0.02 and 0.60,
        # so there are two orders of magnitude of room on the side that matters
        # and the check is not a tolerance anyone tuned.
        #
        # AND IT IS ASKED IN LIGHT, because "saturated" is a statement about
        # light and stopped being one about levels the day a curve arrived. Full
        # white added on top is one of light; through ACES that reaches the file
        # as 232, which is inside a window written as 20..250, so the whole box
        # counted as unsaturated and the lane said the fixture's third stage was
        # not being drawn. It was. In light the same two frames give 0.0000 with
        # the liquid path off and 1.0000 with it on, against the 0.008 and 0.964
        # measured before the curve existed - the bounds did not have to move.
        #
        # The box is INSIDE the pool with room to spare, and it has to be: the
        # first version reached the pool's edge, picked up the floor beyond it
        # and reported 0.089 with the pool fully saturated. That reads exactly
        # like the fixture failing to saturate.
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
    flatsky="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_flatsky.tga"
    mirror="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_mirror.tga"

    # This room's walls are walls, not sky, so the liquid keeps the constant and
    # the only thing r_liquidSsr can change is what the march finds.
    require 'sky cubemap for reflections: none, liquids keep the constant'

    if [ ! -f "$flatsky" ] || [ ! -f "$mirror" ]; then
        report "the pool in a walled room was not photographed twice, so nothing \
here was checked"
    else
        # ONE: the march finds the wall, and finds it in the water.
        #
        # Threshold ten rather than the default forty, for the reason the sky
        # lane gives: the reflection arrives through Fresnel, which over most of
        # a pool is small, so it moves a great many pixels by twenty and few by
        # fifty. --only-inside is what keeps a low threshold honest - the room,
        # the walls and the floor must not move at all, and noise is nowhere in
        # particular while this is somewhere.
        #
        # IN LIGHT, AND THE WINDOW DID NOT HAVE TO MOVE. The count at a
        # threshold of ten went to 56722 when the tone curve came on - twice the
        # ceiling, which is the signature of a march reporting a hit at its
        # first step, and nothing of the sort had happened. A curve lifts the
        # middle of the range, so a reflection that moved a pixel by nine levels
        # before moves it by fifteen now and crosses a bar that is written in
        # levels. Asked in light the same frames give 30006, inside the window
        # that was derived before the curve existed. Two measurements taken on
        # either side of a pipeline change agreeing to within seven per cent is
        # the strongest evidence there is that light is the right currency here.
        # A HANDFUL OF STRAY PIXELS ALLOWED, AND THE NUMBER IS MEASURED.
        #
        # --only-inside with no allowance means "not one pixel of the frame
        # changed outside this box", at a threshold of ten, on a reflection that
        # arrives through Fresnel. That is a bound of exactly zero on a quantity
        # that is one level away from noise over most of the pool, so any change
        # to the frame at all produces a few - and the check then reports a
        # defect that is not there.
        #
        # It did. The projection matrix stopped putting the camera one world unit
        # to the side (see R_SetupProjection), and this lane went red on THREE
        # pixels:
        #
        #     camera one unit off    30006 differ, 0 outside
        #     camera where it is     29979 differ, 3 outside, furthest 214,622
        #
        # The reflection itself moved by 0.09 per cent. Three pixels crossed a
        # threshold of ten forty-two pixels left of the box, which is what a
        # near-threshold pixel does when anything at all moves.
        #
        # THIRTY-TWO, and it is not a tolerance somebody tuned. The failure this
        # clause exists for is a march that reports a hit at its first step and
        # washes the whole surface - tens of thousands of pixels, and the count
        # window above catches it too. Between three and tens of thousands there
        # are four orders of magnitude; thirty-two sits ten times above what was
        # measured and three orders below what it has to catch.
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
        #
        # build_rain names its file rain.jpg and writes a Targa into it -
        # R_LoadImage tries the named extension and then every loader on the
        # extensionless name, so the engine finds it and nobody noticed that the
        # JPEG path had never been executed. libjpeg came up for replacement with
        # no check over it whatsoever.
        #
        # Measured against the floor, which is a Targa, because there is no tool
        # here for "the mean of one box is such-and-such" and no need for one:
        # what matters is that the wall came out dark and blue rather than
        # missing or reversed. Red is where they are furthest apart and blue is
        # where they are closest, and a decoder that swapped the two would report
        # these two numbers the other way round.
        #
        # THESE TWO MOVED, and the numbers are new rather than nudged. The floor
        # they are measured against is no longer 255: it is 232, because a curve
        # stands between the scene and the file now. In light the wall's red is
        # 3.2 against the floor's 254.1 and its blue is 85.5 against the same
        # 254.1 - so the two distances are 251 and 169, where they used to be
        # read as 215 and 70 in levels.
        #
        # The windows below are twenty either side of those, and twenty is what
        # keeps the check the check: a decoder with red and blue the other way
        # round reports 169 for red and 251 for blue, and neither lands in the
        # other's window. That separation is the whole point; the exact width is
        # not.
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
        #
        # Two mutations die on it. The march never reporting a crossing gives
        # nought changed pixels. A hit reported at its first step - the crossing
        # test inverted, the depth comparison the wrong way round - is the
        # interesting one: it survived three checks written before it. It puts
        # the change in the same place and at nearly the same colour, because
        # sixteen units along the ray still projects near the pixel it started
        # from. What it cannot do is cover the same amount of pool - it samples
        # what is straight behind the surface, which is the pool's own floor -
        # and it comes back with 7700 against 21982.
        #
        # THE CEILING HAS NO MUTANT BEHIND IT, and that is worth writing down
        # rather than leaving to be assumed. Two were tried: the grazing fade
        # removed, and then the screen-edge fade removed. They moved the count by
        # nought and by 185 out of twenty-two thousand, because neither fade does
        # much in a room this size - almost no ray here points back at the
        # camera, and almost none of the reflection reaches the border of the
        # frame. The ceiling stays as a bound on a future march that floods the
        # surface. It is not evidence of anything today.
    fi
fi

if [ "${DF3_SMOKE_WATERSKY:-0}" = "1" ]; then
    sky="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_sky.tga"
    nosky="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_nosky.tga"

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
        #
        # r_liquidSkyReflect multiplies the SAMPLED sky and nothing else, so a
        # shader that had gone on using the constant colour would not notice it
        # and these two frames would be the same picture. --only-inside because
        # the room, the walls and the sky itself must not move: the reflection is
        # in the pool or it is a bug somewhere else.
        #
        # Threshold ten rather than the default forty. The reflection is mixed in
        # by Fresnel, which over most of this pool is small, so it shifts a great
        # many pixels by twenty and few by fifty - counting at forty would count
        # its tail. What keeps a low threshold honest is the box: noise is
        # nowhere in particular, and this is somewhere.
        if ! python3 "$HERE/tga_diff_where.py" "$sky" "$nosky" \
                "0.1,0.3,0.9,1.0" 8000 120000 --threshold 10 --only-inside; then
            report "turning the sky reflection off changed nothing in the pool, \
or changed something outside it. Nothing at all is what a surface still reading \
the constant colour gives - the cube is bound and sampled, or it is not"
        fi

        # TWO: the reflection is DIRECTIONAL.
        #
        # This is the check the one above cannot make. A sky sampled in one fixed
        # direction - a normal that never reached the shader, a reflect() whose
        # arguments are the wrong way round, a cube that came out one colour -
        # still changes every pixel of the pool when the tint is turned off, and
        # still passes. What separates it is that two parts of one pool look
        # along two different rays and must therefore come back different
        # colours.
        #
        # The fixture sky is six faces of six strong colours for exactly this
        # reason. Left-far reflects the green face ahead; the right corner
        # catches the red one, so the RED channel is where the two boxes are
        # furthest apart: 4.5 against 17.8.
        #
        # And the control is the same two boxes with the reflection off, where
        # they measure 4.3 and 3.6 - because what is under them then is the
        # pool's own body, and the body has no idea which way anything is
        # pointing. A ceiling on the control is half of this check; without it
        # the pool's bottom stripes would satisfy the floor above on their own.
        #
        # BOTH IN LIGHT, AND NEITHER BOUND MOVED. The curve lifts the dark end
        # hard - the far box reads 4.4 of light and 23 of level - so a
        # difference of eight tenths of light between two dark patches arrives
        # as four levels, and the control's ceiling of 2.5 levels failed on a
        # pool that was behaving exactly as it always had. Asked in light the
        # four numbers come back as 4.4 and 17.6 against the 4.5 and 17.8
        # written above, and 4.2 and 3.4 against 4.3 and 3.6. Two measurements
        # taken years and a pipeline apart, agreeing to two tenths.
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
    off="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_off.tga"
    flat="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_flat.tga"
    wave="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_wave.tga"
    foam="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_foam.tga"
    straight="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_straight.tga"
    dark="$RUN/home/$HOME_DATA_NAME/screenshots/df3_liquid_dark.tga"

    # HOW ROUGH THE SURFACE IS, PER PIXEL.
    #
    # A number no other check in this lane can produce. Every one of them is a
    # difference between two frames, and a difference says nothing about how much
    # a surface changes from one pixel to the NEXT - which is the whole of the
    # complaint that the water looked like corrugated iron.
    #
    # THE CEILING IS BACK WHERE IT WAS, AND THIS TIME IT WAS SETTLED ON A RIVER.
    #
    # The number was 1.726 when the field was four sines with equal slopes,
    # 1.198 after the spectrum was given a falloff, 4.4 on the first pass of the
    # baked ocean tiles, and 1.239 now. The middle value was never right - it was
    # left with a raised ceiling and a note saying so, because this fixture could
    # not tell a field that is too strong from one that simply carries detail.
    #
    # What settled it was a retail map. On yavin1 the first tuning turned the
    # river into a sheet of whipped cream, and the two things responsible were
    # the tilt of the field and a specular exponent that had been WIDENED to stop
    # the pool here glittering. Widening it was backwards: a broad lobe means a
    # large area is bright, and a rough normal puts a great deal of area inside
    # one. What looked like glitter on this pool was the pool being three metres
    # across with every pixel near the highlight at once.
    #
    # The floor is still doing its own job: a surface flattened to nothing
    # measures low too, and "not corrugated" and "not there" must not come back
    # as the same answer. df3_liquid_flat, this pool with the normal turned off,
    # measures 0.307.
    # --light, and the band is the band it always was. What this measures is how
    # much the surface's LIGHT changes from one pixel to the next, which is a
    # property of the wave field; how much the LEVEL changes is a property of
    # where the tone curve happens to put that field. Measured with the curve
    # on and read as levels: 1.741 against a ceiling of 1.45, on a wave field
    # nothing had touched.
    if ! python3 "$HERE/tga_roughness.py" "$wave" 0.35,0.45,0.65,0.70 \
            --light --max 1.45 --min 0.80; then
        report "the water surface is the wrong roughness per pixel. Above the \
ceiling means the fine layers are pushing the normal as hard as the swell - the \
spectrum is flat and the surface reads as corrugated iron. Below the floor means \
there is no wave field left at all."
    fi

    # WHAT THE MAP THINKS IT HAS, before any of the pictures below.
    #
    # Every check in this lane is a difference between two frames of one pool,
    # and a difference is silent about whether the surface reached the liquid
    # path for the reason we think. On retail the same pictures come back
    # unchanged and there are two ways for that to be true - the material was
    # never recognised, or it was recognised and a later stage drew over it -
    # so the engine says which, out loud, and here that sentence is pinned.
    #
    # Both halves. The fixture's pool is one water surface with one stage, so a
    # promotion that stopped working reports zero water, and a stage count that
    # started lying reports one of one. The second is the number that will name
    # the retail defect when it arrives.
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
        #
        # Half alpha of ( 0.0 0.2 0.6 ) over three different backgrounds, each
        # taken as the quantity of light behind that pixel:
        #
        #   the white stripe   a texel of 255, which the sampler linearises to
        #                      1.0        -> 0.5,     0.6,     0.8
        #   the dark stripe    a texel of 16, which linearises to 0.0052 - and
        #                      NOT to 0.0627, which is what the same byte was
        #                      worth before there was a decode
        #                      -> 0.00259, 0.10259, 0.30259
        #   the room beyond    the renderer's marker grey, which is 0.75 of
        #                      light by construction rather than a texel at all
        #                      -> 0.375,   0.475,   0.675
        #
        # Three different backgrounds under one surface in one frame: the pool
        # is there, it is blending, and it is blending against what is actually
        # behind each pixel. tone_light turns each composite into the level it
        # has to be on the screen; all three were predicted before this run and
        # all three are in the frame to the byte.
        for want in "$( tone_light 0.5,0.6,0.8 ):15000" \
                    "$( tone_light 0.00259,0.10259,0.30259 ):3000" \
                    "$( tone_light 0.375,0.475,0.675 ):20000"; do
            if ! python3 "$HERE/tga_has_colour.py" "$off" "$want"; then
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

        # Foam lives where the body is THIN, which on this pool is the near edge
        # and therefore the bottom of the frame. A band across the deep end means
        # the thickness is being read with its sign the wrong way round.
        # THRESHOLD TWENTY, and the number moved because the picture did.
        #
        # The default of forty is right for something that REPLACES what was
        # there, and the froth used to: it was drawn over a pool with a hard
        # edge, so the pixel under it was water. The surface fades in at the
        # shore now - r_liquidEdge - so where the foam sits the water is already
        # part transparent and the fixture's floor is pure white underneath.
        # White froth over a white floor moves a channel by twenty, not by
        # forty, and the check came back with nought where it wants thousands.
        #
        # It is the same claim measured at a threshold the effect can reach:
        # 16904 pixels, centred at 0.52,0.84, which is the near edge. On a map
        # whose bottom is not white this would never have come up.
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
        #
        # There was a check here comparing the frame with r_liquidCaustic 0
        # against the one with 0.5, and it was a good check: it asserted the web
        # was in the pool and at the deep end, because a projection that landed
        # on the surface rather than on the bottom would put it on the water like
        # dirt. It now reports zero pixels changed, correctly, because the two
        # frames are identical.
        #
        # Caustics were the reason the wave field was a sum of sines - the
        # thin-lens approximation wants the surface's curvature, and only a
        # closed form hands that over for nothing - and that decided what the
        # water looked like. They were dropped for the water. The screenshots are
        # still taken, so the pair is here to be measured again if a caustic
        # comes back off the baked field.
    fi
fi

# The map's furniture, and whether it is there when the level appears.
#
# Two frames of the same scene, thirty frames apart and two hundred frames
# apart, and the whole assertion is that they agree. A prop that is in the
# settled frame and not in the early one is a prop that arrived after the level
# did - which is the shape of what was reported from hardware, a tree in the
# first mission that is not there and then is.
#
# An equality on the count rather than presence in both, because "arrived late"
# is not the only way to be wrong and the others are cheaper to catch here than
# anywhere else: a prop drawn at the wrong LOD, or drawn and then re-registered
# under a different handle, changes the count without ever being absent.
if [ "${DF3_SMOKE_MAPENT:-0}" = "1" ]; then
    early="$RUN/home/$HOME_DATA_NAME/screenshots/df3_prop_early.tga"
    late="$RUN/home/$HOME_DATA_NAME/screenshots/df3_inmap.tga"

    if [ ! -f "$early" ] || [ ! -f "$late" ]; then
        report "the map's prop was never photographed, so nothing here was checked"
    else
        # Cyan, and nothing else in this fixture is. Five thousand is well under
        # the five thousand seven hundred odd it measures and far above any
        # stray blend at its edge, so this fails on a missing prop rather than
        # on antialiasing.
        #
        # The material says rgbGen const ( 0 1 1 ) and this asks tone() what
        # that lands on, which is not 255 any more: full in a channel is a
        # QUANTITY of light, and a tone curve is exactly the thing that stops
        # full light and twice full light being the same pixel.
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
#
# df3/skin_body is rgbGen const ( 0 1 0 ), so it is exactly 0,255,0 whatever the
# light grid is doing - which is why the fixture's skins are written that way and
# why this can be an equality rather than a tolerance. The model beside it names
# no shader of its own, so if the fallback to model_default.skin is not there
# these pixels are not green, they are the default shader.
#
# Green anywhere in the middle of the frame is the whole assertion. Where exactly
# a man stands in it depends on the third-person camera, and this check is about
# what he is wearing.
if [ "${DF3_SMOKE_SKINFALL:-0}" = "1" ]; then
    if [ ! -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_char_front.tga" ]; then
        report "the character was never photographed, so nothing here was checked"
    elif ! python3 "$HERE/tga_colour_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_char_front.tga" \
        "$( tone 0,1,0 )@0.25,0.0,0.75,1.0"; then
        report "a skin that would not register left the model with no textures - the fallback to model_default.skin is missing"
    fi
fi

# A shading seam, closed.
#
# This is the first check on this bench that can see a lighting change at all.
# Every other model here is rgbGen const, so no normal, light or shading term
# could move a pixel of one; the seam model is lit through the light grid and
# its colour is a function of its normals. See make_test_seam.py.
#
# What is measured is the biggest jump between two neighbouring pixels inside the
# model - not a colour, because both sides of a seam are the same material lit
# differently. Measured, with the model held still and everything else identical:
#
#     r_weldModelNormals 0    biggest step 94
#     r_weldModelNormals 1    biggest step  1
#
# so the gate sits at twenty: far above what a welded model produces and far
# below an unwelded one. It is a real A/B rather than a guess at a tolerance, and
# it is the negative control for the weld as well - turn the cvar off and this
# stage fails.
#
# WITH NORMAL MAPPING ON THE NUMBER IS DIFFERENT, and the reason is a defect
# rather than noise, so it gets its own limit rather than a widened one.
#
# Measured across the fix for the NaN in the specular term, same model, same
# camera, same binary otherwise:
#
#   r_normalMapping 0                     37035 pairs, biggest step  1
#   r_normalMapping 1, specular poisoned  37035 pairs, biggest step  1
#   r_normalMapping 1, specular honest    42983 pairs, biggest step 35
#
# The middle row is the point. While Fs was NaN the specular term wrote black,
# those pixels fell outside the range this check measures, and the seam was
# invisible because half the shading was missing. Fixing the NaN did not create
# a seam; it stopped hiding one.
#
# What the remaining step is: welding closed the NORMAL discontinuity, and the
# specular term also depends on the TANGENT, which is still discontinuous across
# a UV seam - the basis flips and the reflection vector with it. That is open
# defect 7 in the notes, the half described there as "the pattern, not the
# lighting", and it now has a number: thirty-five.
#
# Forty rather than twenty here, so the lane fails on a regression from
# thirty-five without failing on thirty-five itself. When the tangent seam is
# fixed this comes back to twenty and the two limits become one again.
SEAM_MAX_STEP=20
if [ "${DF3_SMOKE_PBR:-0}" = "1" ] || [ "${DF3_SMOKE_PHYS:-0}" = "1" ]; then
    SEAM_MAX_STEP=40
fi

# NOT ON A LANE THAT ADDED A LIGHT, and this is the same medicine as the
# occlusion term over the tcMod lane.
#
# Both seam checks ask one question: is this model shaded by its own normals?
# The premise is that the only light on it is the fixture's ambient, so what
# varies across the shape is the geometry. A lane that switches r_headlight on
# has broken that premise on purpose - such a lane offsets the light off the
# camera axis precisely so the man is lit from the side, because a light AT the
# eye leaves no shading gradient to change - and the shadow map lane goes
# further, at three times white.
#
# Measured on the shadow map lane: the shape is 185 in every pixel of it, span
# nought, against 185..255 on the default lane. That is not a model that lost
# its normals, it is a model lit flat from where the camera is standing. The
# lane has been red on GitHub for at least fourteen commits for this, and a
# check that is always red is a check nobody reads.
if [ "${HEADLIGHT_ON:-0}" = "1" ]; then
    SEAM_CHECKS=0
else
    SEAM_CHECKS=1
fi

if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "${DF3_SMOKE_FOG:-0}" != "1" ] \
   && [ "$SEAM_CHECKS" = "1" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_seam.tga" ]; then
    if ! python3 "$HERE/tga_max_step.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_seam.tga" \
        --dominant r --min 40 --max-step "$SEAM_MAX_STEP"; then
        report "the model's shading has a hard step across a seam its normals should have closed"
    fi
fi

# The same model, drawn through the other path, lit at all.
#
# One frame instead of two decides which of two draw paths the engine uses
# (tr_mesh.cpp): the vertex buffer for a single frame, the batch for more. They
# arrive at a colour by different routes and only one of them was ever exercised
# here.
#
# The check is on RANGE rather than on a step, and that is the point: the strip's
# pairs point their normals around a circle, so a model that is lit has light and
# dark parts, and a model whose shading ignores its normals is one flat colour -
# which has no steps in it either, so a step check alone would pass it.
#
# Measured: a hundred and twenty-seven shades down this path. The threshold is
# thirty, which is far above the two or three units a flat surface produces and
# far below what a working one gives.
#
# AND IT IS ASKED ABOUT LIGHT, NOT ABOUT LEVELS. The span in levels depends on
# where in the tone curve the model happens to stand, and a curve is nearly flat
# at the top: the day one went on by default this model's span fell from 39
# levels to 19 without one thing about its normals, its weld or its light
# changing. In light it was 96 before and 96 after. Thirty is the same bar it
# always was, now asked in the units the question is actually about. See
# tone.py.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ "${DF3_SMOKE_FOG:-0}" != "1" ] \
   && [ "$SEAM_CHECKS" = "1" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_seam1.tga" ]; then
    if ! python3 "$HERE/tga_max_step.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_seam1.tga" \
        --dominant r --min 40 --min-range-light 30; then
        report "a model drawn through the vertex buffer is not lit by its normals"
    fi
fi

# The wipe's boundary is a ramp rather than a step. See tga_soft_edge.py; the
# bar is a hundred and the band is a tenth of the screen, so there is room
# either side of it.
#
# The frame only exists when the sky map was loaded - the save-and-load lane
# stops after the first map, and the first map has nothing to wipe to. Tested by
# the file rather than by repeating the condition that produced it, so that a
# change to the run order cannot leave this checking a stale frame from the run
# before it: the run directory is new every time.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_wipe.tga" ]; then
    # --light-ui, because a blend is linear in what it blends and the encode is
    # not linear at all. The wipe is drawn at the two-dimensional stage, so what
    # sits between its ramp and the file is the sRGB encode alone - and an
    # encode is flat at one end, which turns neighbouring pixels of a ramp into
    # EQUAL pixels, and an equal pair ends a monotonic run.
    #
    # A HUNDRED, and the tool reads every row now rather than the middle one.
    # The old bar was forty against a middle-row read, and the two together were
    # measuring the fixture rather than the wipe: on the water-sky lane the
    # middle row lands in a flat green sky face and gave 20 - the same 20 that
    # lane's ordinary map frame gives with no wipe in it. Over the whole frame
    # the four lanes that photograph a wipe give 130 to 140, frames with no wipe
    # give 57 to 73, and the same wipe quantised to two levels gives 9. A
    # hundred sits between those groups instead of inside one.
    if ! python3 "$HERE/tga_soft_edge.py" 100 --light-ui \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_wipe.tga"; then
        report "the screen wipe's edge is a step, not a ramp"
    fi
fi

# Vertex animation moves the model. The box is the whole frame rather than a
# corner of it, because where the square lands depends on the camera and the
# question here is only whether the two frames are different pictures. Sixteen
# hundred pixels is a fifth of the square's area at this distance - enough that
# a stray pixel of dithering cannot pass, little enough that the exact placement
# does not matter.
#
# AND THE PAIR ALONE WAS NOT A CLAIM ABOUT THE MODEL, which is what the margin
# ranking found. This check sat second from the top of every lane that takes
# these frames:
#
#     tga_diff_where/df3_md3_b:df3_md3_a/count  slack 40.52  measured 66430  min 1600
#
# Forty bound-widths, no ceiling and no --only-inside, which makes the claim
# "something somewhere changed". Measured on the saved frames with the check
# exactly as it stood:
#
#     df3_md3_a against df3_md3_b                        66430   passes
#     df3_md3_a against df3_inmap (the same room with
#     NO MODEL IN IT AT ALL)                             33306   passes
#
# The defect it would sit through is larger than the one it was written for.
#
# So the model is photographed away as well, and the two halves are asserted
# separately: each frame has to differ from the empty room, which is what says
# the model is THERE, and the pair has to differ from each other, which is what
# says it MOVED.
#
# The three numbers check each other by arithmetic on a healthy run:
#
#     a against none    33306
#     b against none    33124
#     a against b       66430   = 33306 + 33124, exactly
#
# The silhouettes do not overlap, so "it moved" is the SUM of the two "it is
# drawn". 33306 is also the number the comparison against df3_inmap gave.
#
# SEEN TO FAIL, two mutations, a lane run each:
#
#   testmodel with no arguments before frame b   b-against-none goes to 0 and
#                                                its report is the only one -
#                                                a-against-b reads 33306 and
#                                                STILL PASSES. The hole is
#                                                reproduced on demand and the
#                                                run is red anyway.
#   frame 1 photographed twice                   a-against-b goes to 0 and its
#                                                report is the only one; both
#                                                presence claims stand.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" ]; then
    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" \
        "0.0,0.0,1.0,1.0" 1600; then
        report "the animated model is not in its first frame at all - so the \
pair below would be comparing two pictures of an empty room"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_none.tga" \
        "0.0,0.0,1.0,1.0" 1600; then
        report "the animated model is not in its second frame at all"
    fi

    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_a.tga" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_md3_b.tga" \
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
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_cross.tga" ] \
   && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_nocross.tga" ]; then
    if ! python3 "$HERE/tga_diff_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_nocross.tga" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_cross.tga" \
        "0.47,0.47,0.53,0.53" 2800 5600 \
        --light --crop 0.35,0.30,0.65,0.70; then
        report "the crosshair is not a centred disc"
    fi
fi

# The fog pass, measured in both directions against the same floor.
#
# RB_FogPass had never been reached by a headless run - the generated map had no
# fogs and the retail maps are not in this repository - so a second blended pass
# over every fogged surface, its shader permutation and its texture coordinate
# generation were all unexecuted. They run now, including under the sanitizers
# and the validation layer.
#
# The two frames are one standing position seconds apart, differing by r_drawfog
# alone, so the floor is the same floor in both. Without fog it is the unfogged
# white of its own texture; with fog it is not, because the fog colour is one
# nothing else in the fixture uses.
#
# The numbers are not arbitrary. The floor comes out around (245, 168, 245),
# which is what the blend asks for: the fog is (0.9, 0.1, 0.9) and at this
# distance its alpha is about 0.38, so red is 0.898 * 0.38 + 1 * 0.62 = 0.96,
# and green is 0.098 * 0.38 + 0.62 = 0.66. Asserting the white rather than the
# blend keeps the check independent of where exactly the camera stands, which is
# the one thing about this bench that has repeatedly turned out not to be fixed.
if [ "${DF3_SMOKE_FOG:-0}" = "1" ] && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_fog.tga" ]; then
    if ! python3 "$HERE/tga_has_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_nofog.tga" "$( tone 255,255,255 ):2000" >/dev/null; then
        report "the floor is not unfogged white in df3_nofog.tga - nothing to compare against"
    fi
    if python3 "$HERE/tga_has_colour.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$( tone 255,255,255 ):2000" >/dev/null 2>&1; then
        report "the floor is still unfogged white in df3_fog.tga - the fog pass did nothing"
    fi

    # Volumetric fog: the same fog, coloured by the map's light grid.
    #
    # Three assertions, and the shape of them is the whole lesson of this lane.
    #
    # The first is the obvious one - the frame changed. It is also the weakest,
    # and on its own it is worthless: a march that reads ONE cell of the volume
    # everywhere changes every fogged pixel too. That version was written, and
    # mutation-tested, and passed. Counting differing pixels cannot tell a
    # volume from a constant.
    #
    # The other two can. The volume under this fixture is split along X, bright
    # on one side and dim on the other, and the two boxes sit at the left and
    # right edges of the frame at the same distance from the camera - so fog
    # thickness is not what separates them, light is. With the effect on they
    # have to be far apart; with it off they have to agree, and that last one is
    # the control: it is the same measurement on a frame where the answer is
    # known.
    #
    # Blue, because this fog is magenta: red saturates the moment the modulation
    # goes above one and stops carrying information, green is small, blue has
    # the range. Measured on this fixture: 7 apart with the effect off, 45 with
    # it on.
    #
    # ONE THRESHOLD, IN LIGHT, ON BOTH SIDES. The effect was converted and the
    # control was not, so the control was passing at 4.4 against a bar of 15
    # while the same measurement in light is 17.3 - it was passing because the
    # curve had squashed it, not because the fixture is clean. Both sides ask in
    # light now, and both ask the same number.
    #
    # 31 is derived rather than chosen. The failure this lane exists to catch -
    # a march that reads one cell of the volume everywhere - makes the
    # volumetric frame equal the ordinary one, so these two measurements ARE the
    # two sides of the bar: 17.3 with the effect off and 56.3 with it on. The
    # value with the most room on both sides is their geometric mean, and that
    # is 31.
    #
    # Measured by the session of 28.08 22:52, which had no bridge and could not
    # run the lane on the fast machine; re-run here before it was believed.
    vol="$RUN/home/$HOME_DATA_NAME/screenshots/df3_fogvol.tga"
    left="0.02,0.60,0.16,0.98"
    right="0.84,0.60,0.98,0.98"

    if [ ! -f "$vol" ]; then
        report "the fog was not photographed with the light volume on"
    else
        if ! python3 "$HERE/tga_diff_where.py" \
                "$RUN/home/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$vol" \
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
                "$RUN/home/$HOME_DATA_NAME/screenshots/df3_fog.tga" "$left" "$right" b --light --max 31; then
            report "the two sides of the frame already disagree with the light \
volume switched OFF, so the check above is measuring the fixture rather than \
the effect"
        fi
    fi
fi

# The texture ceiling, checked against a texture rather than against the number
# the renderer prints about itself.
#
# The sky room's floor is 4096 texels wide. The renderer used to clamp every
# texture to 2048 - not because of hardware, which reports 16384 here, but
# because maxTextureSize was derived from the block size of an image memory
# allocator that had already been replaced by VMA, and because ResampleTexture
# kept its column tables in a fixed array of that size. Under that ceiling this
# line reads 2048 and 32, and nothing anywhere says a texture was halved.
#
# imagelist is asked for at the end of the run for this one line. Only the lanes
# that reach the sky room have loaded the texture at all - the savegame lane
# spends its second map on a save and load round trip instead.
#
# THE FORMAT COLUMN IS NOT WHAT THIS IS ABOUT, and naming it was a mistake. The
# pattern used to say (RGBA|sRGB), so the day colour art moved to a compressed
# sRGB block the line stopped matching and the lane reported that the texture
# ceiling was back - which it was not. A check that fails for a reason it does
# not name is worse than no check. It anchors on the width and the name now,
# which is the whole of the question it asks.
if [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_sky.tga" ] &&
   ! grep -qE "4096 +64 +[A-Za-z0-9]+ .*textures/df3/wide" "$RUN/run.log"; then
    report "the 4096-wide floor texture was not kept at 4096 - the texture ceiling is back"
    grep -E "textures/df3/wide" "$RUN/run.log" | tail -2
fi

# THE FACE IS ASKED FOR BY DOMINANCE AND NOT BY LEVEL, and the stripe still by
# level, because the two halves are different questions.
#
# The face colour was written here as rgb(0,153,0) - the exact eight-bit value
# the fixture's texture has when nothing has been done to it. That was never the
# question; the colour is a TAG saying which of the six images this is. A tone
# curve moves every level in the frame by design, and so does a colour space, so
# a check that names a level is a check that says the renderer must not change.
# Both landed on the same day and this went red on both.
#
# What replaces it asks what covers most of the middle of the screen and where
# its centre of mass is - which is "a face is drawn, and it is this way up" -
# and the four faces are then required to be four DIFFERENT colours, which is
# "and it is the right one". Neither half names a number the renderer chose.
#
# The stripe keeps its exact black: nought is nought through any curve, and it
# is what says which way up the face is.
if [ "${DF3_SMOKE_PLAIN:-0}" != "1" ] && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_sky.tga" ]; then
    if ! python3 "$HERE/tga_dominant.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_sky.tga" \
        --box 0.3,0.2,0.7,0.8 --min-share 0.6 --centre 0.3,0.2,0.7,0.8; then
        report "the sky face is not drawn, or not where it should be"
    fi
    if ! python3 "$HERE/tga_colour_where.py" \
        "$RUN/home/$HOME_DATA_NAME/screenshots/df3_sky.tga" \
        "0,0,0@0.0,0.3,1.0,0.7"; then
        report "the sky is not the way up it should be"
    fi
fi

# The other three headings. Which image each one shows is sky_texorder at work:
# the face along +X is "rt", along -X is "lf" and along -Y is "ft", and the two
# that get swapped by that table are exactly the pair a naive reading gets
# backwards.
#
# The black stripe is asserted too, and it is the orientation half of the check:
# the base colour alone says which image was sampled, not which way up it went.
# Each face carries its stripe down one edge, so on screen the stripe is a
# vertical band and its centre of mass sits at mid height. Turn any face a
# quarter turn and that band lies down: the stripe runs along the top or bottom
# edge of the face instead, which either pushes the centroid out of the middle
# band or takes it off screen entirely. Either way this fails, which is what it
# is for - the colours passed on a sky whose faces were all quarter-turned.
#
# A half turn is not caught here, because two stripes are on screen at once and
# a half turn swaps them. tests/sky_projection_test.cpp checks the corners
# against the specification by hand and does catch it.
sky_view() {
    local shot="$RUN/home/$HOME_DATA_NAME/screenshots/$1.tga"; shift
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

if base_block && [ -f "$RUN/home/$HOME_DATA_NAME/screenshots/df3_sky.tga" ]; then
    sky_view df3_sky_rt "+X (rt)"
    sky_view df3_sky_lf "-X (lf)"
    sky_view df3_sky_ft "-Y (ft)"

    # AND THE FOUR ARE FOUR, which is the half that says which face is which.
    #
    # Each shot on its own only says "a face is drawn here, this way up". The
    # fixture's six sky images are six different colours on purpose - see
    # sky_texorder - so four headings that come back with the same dominant
    # colour are four views of one face, which is what a broken texture order
    # looks like. Compared against each other rather than against a level, so
    # this survives a tone curve, a colour space, and the next one.
    sky_faces=""
    for face in df3_sky df3_sky_rt df3_sky_lf df3_sky_ft; do
        shot="$RUN/home/$HOME_DATA_NAME/screenshots/$face.tga"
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
#
# tr.sunLight is what a map's q3map_sun line says its sun is: a colour and an
# intensity. Until today it had no readers anywhere in the tree - parsed,
# normalised, scaled and dropped - and only the DIRECTION survived, to place a
# billboard that is off by default and to aim the highlight on water. Outdoor
# light in this engine was entirely baked.
#
# The room's own light is switched off for these frames, so r_sunLight 0 against
# 1 is the whole of what is being measured rather than a small part of a large
# number. Measured in light, on the model, with a sun from due east at forty
# degrees up:
#
#   facing the sun    12.84 -> 38.73   +25.89
#   facing away       12.84 -> 14.47    +1.63
#
# TWO VIEWS AND NOT ONE, because one view cannot tell a sun from an ambient. A
# term that lifts every pixel equally would give the same number from both
# headings; a sun gives sixteen times more from one than from the other, and
# that ratio is the assertion. Each side is bounded from above as well as below
# for the usual reason - a bound in one direction is satisfied by anything large
# enough, including a term that has stopped being directional and started being
# a flat add.
if [ "${DF3_SMOKE_SUN:-0}" = "1" ]; then
    SUNSHOT="$RUN/home/$HOME_DATA_NAME/screenshots"
    SUNBOX=0.42,0.34,0.57,0.66

    for yaw in 90 270; do
        if [ ! -f "$SUNSHOT/df3_sun_0_$yaw.tga" ] || [ ! -f "$SUNSHOT/df3_sun_1_$yaw.tga" ]; then
            report "the sun pair at yaw $yaw was not photographed"
        fi
    done

    if [ -f "$SUNSHOT/df3_sun_1_90.tga" ] && [ -f "$SUNSHOT/df3_sun_0_90.tga" ]; then
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sun_1_90.tga" "$SUNSHOT/df3_sun_0_90.tga" \
                "$SUNBOX" l --min 18 --max 34 --light; then
            report "the map's sun does not reach a model from the side it shines on, or reaches it by an amount its q3map_sun line does not say"
        fi
    fi

    # THE SUN ON THE WORLD - four claims, and each of the last three exists
    # because the first one on its own has been passed by a bug.
    #
    # The first version of this measured nothing at all and said so honestly,
    # and the fault was not in the renderer: the run directory carried a
    # shaders.pak compiled three hours before the shader was written, so the
    # SPIR-V being executed had no sun term in it to run. Copying the engine
    # and leaving the compiled shaders behind is a mistake that produces a
    # clean, confident zero. It is why FLOOR below is not enough by itself -
    # a zero and a wrong number look the same until something says what the
    # number should be.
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
        # ONE: it reaches the floor at all. Measured 14.18.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunworld_1.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                "$SUNW_FLOOR" l --min 8 --max 22 --light; then
            report "the map's sun does not light a world surface, or lights it by an amount its q3map_sun line does not say"
        fi

        # TWO: IT IS THE MAP'S COLOUR AND NOT A GREY.
        #
        # The fixture's line is "q3map_sun 1 0.8 0.6", so what arrives has to
        # arrive warm in that proportion. Measured on the floor: r 17.27,
        # g 13.65, b 10.30 - which is 1 : 0.79 : 0.60 against the line's
        # 1 : 0.8 : 0.6. An ambient term, a wrongly-normalised colour and a
        # white sun all pass claim one and fail here.
        for pair in "r:14:21" "g:11:17" "b:8:13"; do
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
        # 14.18 at one and 56.00 at four, in light units: 3.95x, and the bar
        # below is that ratio with room either side. A clamp, a saturated
        # surface or a term that ran once and cached would all sit at claim one
        # and miss this.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunworld_4.tga" "$SUNSHOT/df3_sunworld_0.tga" \
                "$SUNW_FLOOR" l --min 40 --max 76 --light; then
            report "the sun on the world does not scale with r_sunLightWorld the way a multiplier has to"
        fi
    fi

    # THE SUN'S CASCADES, IN THE ATLAS - PBR-42.
    #
    # The corner box is the whole shadow atlas scaled to one block: at 1280x720
    # the side is a fifth of the shorter edge, 144, and the width is that times
    # three over two, 216. As fractions of the frame that is the top-left
    # 0.16875 by 0.2. Written out because a box quietly wrong by a few pixels
    # reads tile 0 as tile 1 and every claim below becomes a claim about the
    # neighbour.
    SUNATLAS_BOX=0.0,0.0,0.16875,0.2

    if [ -f "$SUNSHOT/df3_sunatlas.tga" ]; then
        # ONE: something is in the near cascade. A floor, four walls and a
        # canopy, seen from a volume a few hundred units across, cover a
        # measurable part of a tile - 14.9% - and the ceiling on the bound is
        # what says it is a picture of a room rather than a tile filled edge to
        # edge by a plane the fit got wrong.
        #
        # It was 33.1% before the sky stopped being a caster, and that is the
        # honest reason this number moved: most of what used to fill this tile
        # was the sky brush, which does not stop light and had no business
        # being in a shadow map. See R_AddShadowSurf.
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
        #
        # The near cascade's volume is a few hundred units across and the room
        # overflows it; the far one is thousands and the same room is a speck in
        # the middle. So coverage falls off from tile 0 to tile 3 - measured
        # 14.9, 3.9, 1.2, 0.3, which is 3.8x, 3.3x and 4.0x.
        #
        # BY A RATIO AND NOT MERELY DOWNWARDS, and the difference was measured
        # rather than argued. Fitting every cascade to the whole view instead of
        # to its own slice gives 0.6, 0.6, 0.6, 0.6 - four equal numbers, which
        # "does not go up" accepts and which is exactly the defect this claim
        # exists to catch. 1.6x has room under the three real ratios and no room
        # at all for equality.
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
        #
        # shadowmap.frag paints the clear value pure blue so that "nothing was
        # written here" is visible; the debug view draws nothing at all when the
        # block was never filled. So the count of that one colour goes from
        # thousands to none. Counted over the whole frame rather than the box
        # because nothing else in this fixture is pure blue - and if anything
        # ever is, this is the check that will say so rather than quietly
        # passing.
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
    #
    # setviewpos took a position and a yaw and cleared every other angle, so
    # every frame this bench has taken in its life has been level with the
    # horizon and nothing above it could be photographed at all. It takes an
    # optional pitch now, and this is the pair that says so.
    #
    # WHERE THE SKY IS, rather than what colour it is. The fixture's side face
    # is one flat colour and it is above the horizon: level with the horizon its
    # centre of mass sits in the upper half of the frame, and pitched forty
    # degrees up it sits in the LOWER half, because looking up pushes the
    # horizon down. Measured 0.342 and 0.755.
    #
    # A colour check alone could not say this - the same face is in both frames
    # and is the same colour in both. What moves is where it is.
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
        # ONE: under the canopy, filling the atlas darkens the floor. Measured
        # 14.65 - which is the sun's whole contribution there, and claim two is
        # what says so.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_off.tga" "$SUNSHOT/df3_sunshade_on.tga" \
                "$SUNSHADE_IN" l --min 9 --max 21 --light; then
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

        # FOUR: and that same floor is lit by the sun in the first place - 13.58
        # - which is what stops claim three from passing on a box the sun never
        # reached. Without it, a box aimed at a wall would satisfy claim three
        # perfectly.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$SUNSHOT/df3_sunshade_off.tga" "$SUNSHOT/df3_sunshade_nosun.tga" \
                "$SUNSHADE_OUT" l --min 8 --max 18 --light; then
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
#
# r_autoExposure was written, finished and switched off, and the lane that
# covered it varied the KEY - what average the exposure aims at - which proves
# the arithmetic runs and not that the measurement follows the picture. That is
# the whole point of an adapting eye, and nothing here had ever asked for it:
# this fixture is a bright white room, the exposure sits on its lower clamp, and
# a check that only ever sees a value on its clamp is satisfied by a constant.
#
# r_fastsky changes what fills the top of the frame and leaves the floor alone,
# so the floor is the same surface in both shots and the only thing that can
# move it is the exposure. Measured with a probe on the readback itself:
#
#   sky drawn     frame measured 0.8262   exposure -> 0.250
#   sky skipped   frame measured 0.3062   exposure -> 0.588
#
# and in the frame, on the floor, in light: 18.73 with the sky drawn against
# 31.04 without it. The same floor, one and two thirds as bright, because the
# eye opened.
#
# THE CONTROL IS THE OTHER HALF, and without it this measures nothing. The same
# two scenes are photographed first with the exposure held fixed: if the floor
# moves there too then r_fastsky is doing something to the floor and the pair
# below is measuring that. It does not - the two fixed shots agree - and that is
# what makes the second pair a measurement of the eye.
if [ "${DF3_SMOKE_TONEMAP:-0}" = "1" ]; then
    TSHOT="$RUN/home/$HOME_DATA_NAME/screenshots"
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

        if ! python3 "$HERE/tga_mean_delta.py" \
                "$TSHOT/df3_tone_scene_dark.tga" "$TSHOT/df3_tone_scene_lit.tga" \
                "$TBOX" l --min 9 --max 21 --light; then
            report "the exposure did not follow the scene: the same floor is the same brightness whether the frame around it is dark or bright"
        fi
    fi

    # AND THE BLOCK PUT EVERYTHING BACK, which nothing used to ask.
    #
    # df3_inmap is taken before this lane's config runs, from the same place;
    # df3_tone_restored is the last thing the config does. If the block has left
    # the renderer as it found it the two are the same picture, at a threshold
    # of one.
    #
    # This is the check that would have caught the defect the config's comment
    # describes above: with `set r_toneMap 0` in place of the reset, 905116 of
    # 921600 pixels differ - 98.2 per cent of the frame - and every shared check
    # after the block went on measuring that frame and passing.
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
#
# The room's own light is switched off for these frames (r_ambientScale and
# r_directedScale at zero, no dynamic lights), so what is left on the character
# is r_entityMinLight and nothing else. Measured in that box, in light:
#
#   r_entityMinLight 0      0.08     a silhouette - the map gives it nothing
#   r_entityMinLight 32    18.27     id Tech 3's constant, and the old default
#   r_entityMinLight 255  145.63     the number is a scale, not a switch
#   the map's light back  158.68     of which the add above is about an eighth
#
# Three assertions and each is a different claim. That the setting reaches the
# renderer at all; that it is not a switch, because 255 has to be far brighter
# than 32 and a boolean would make them equal; and the pair of bounds on 32,
# because a value pinned from one side only is satisfied by anything large
# enough, including a clamp.
#
# THIS CHECK HAS BEEN SEEN TO FAIL TWICE, and neither time by mutating it.
#
# Its first version measured the fixture's player, and reported 0.00 for every
# pair. The reason is worth keeping and is BEN-76: every character material in
# this fixture is rgbGen const, chosen so that "the wrong skin" is a colour
# rather than a shrug, which also means the light never reaches the pixels. Any
# lighting value whatever would have produced the same picture. The man was in
# the frame the whole time - he was a green rectangle.
#
# Its second version gave that player a lit material instead, and then the SEAM
# check went red: it scans for a shape and reports the biggest step of shading
# inside it, and a lit man standing in the room is a bigger shape with a harder
# edge than the model it was written for. 28870 pairs and a step of 42 where his
# edge meets the floor, against 17280 and a step of 1. A lane that changes what
# the shared frames contain has changed every check that reads them.
#
# So it measures a testmodel, which is in the frame for four shots and gone
# again.
if [ "${DF3_SMOKE_MINLIGHT:-0}" = "1" ]; then
    MINSHOT="$RUN/home/$HOME_DATA_NAME/screenshots"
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
        #
        # df3_minlight_lit is the fourth shot: the same model, the same
        # r_entityMinLight 255, and the map's light PUT BACK. The comment beside
        # the screenshot in the cfg has called it the control of this lane since
        # the day it was written - "if this frame is the same as the three above
        # then nothing this lane is about is in the picture" - and no line in
        # this file opened the file. A control that exists as a picture but not
        # as a claim has never been asked anything.
        #
        # WHAT IT ASSERTS THAT THE THREE ABOVE CANNOT. All three are a
        # DIFFERENCE of two r_entityMinLight values, and a difference is blind
        # to everything the two frames have in common. If r_ambientScale 0 or
        # r_directedScale 0 stopped taking effect, the map's light would lie
        # under all three frames equally, all three differences would come out
        # unchanged, and the lane would pass while measuring minimum light ON
        # TOP OF map light - a different quantity from the one it is named for.
        #
        # MEASURED, in the box, in the light: the model reads 158.68 with the
        # map's light and 145.63 without it, 13.05 apart. So at 255 it is not
        # saturated - which is the risk worth checking BEFORE writing a check at
        # all, because a saturated model would give 0.00 here whether the lane
        # was healthy or not.
        #
        # MUTATION - the map's light returned to the measuring phase, 0.6 and 1
        # instead of 0 and 0:
        #
        #     32 against 0      18.16   in 12..26   passes
        #     255 against 0    139.12   >= 100      passes
        #     255 against 32   120.96   >= 90       passes
        #     lit against 255    0.00   >= 6        FAILS, and it is the only
        #                                           failure of the four
        #
        # The bound of 6 stands between the mutation's 0.00 and the run's 13.05.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$MINSHOT/df3_minlight_lit.tga" "$MINSHOT/df3_minlight_255.tga" \
                "$MINBOX" l --min 6 --light; then
            report "the map's light makes no difference to the model, so r_ambientScale 0 and r_directedScale 0 were not what darkened it - the three pairs above are measuring minimum light on top of map light"
        fi
    fi
fi

# THE GRID OVER THE BREAK, JUDGED IN A FRAME.
#
# What the fixture put in the file, and what the loader makes of it:
#
#   low half of x    (100, 25, 25)   x4 -> (400, 100, 100)  ->  (255, 63, 63)
#   high half of x   (200, 50, 50)   x4 -> (800, 200, 200)  ->  (255, 63, 63)
#
# so the two halves are a factor of two apart on disk and identical in memory.
# The models standing in them therefore have to read THE SAME, and that is the
# claim: not "the grid works", which every other grid check in this file
# already makes, but "past the break the grid carries a hue and nothing else".
#
# MEASURED, and the control is the other fixture rather than a mutation of the
# check. DF3_SMOKE_GRIDHOT_FIXTURE picks which grid the room is built with:
#
#   --gridhot     high 51.02   low 51.02   apart by -0.00   green
#   --gridsplit   high 19.49   low 52.11   apart by -32.62  RED, both checks
#
# The second row is what makes the first one worth printing. Same room, same
# model, same walk, same box - and the only thing that changed is whether the
# two grid records sit over the overbright break. Under it they are 32 light
# apart; over it they are the same picture.
#
# BOTH checks fail on the control, and that is deliberate rather than
# redundant: the frame check fails because the halves disagree, and the shift
# check fails because the loader reports 100.0% zero times instead of twice.
# Either one alone would leave a way for the lane to pass on a fixture that had
# quietly stopped being hot.
#
# THIS CHECK IS MEANT TO GO RED ONE DAY, and that is written here rather than
# left to be discovered. It pins what the byte-domain shift costs TODAY. On the
# day PBR-35 gives the grid somewhere with range to multiply into - a float
# path, or the shader - the two halves will separate and this will fail. The
# right response then is to swap the bound, not to widen it.
if [ "${DF3_SMOKE_GRIDHOT:-0}" = "1" ]; then
    GRIDSHOT="$RUN/home/$HOME_DATA_NAME/screenshots"
    GRIDBOX=0.42,0.34,0.57,0.66

    if [ ! -f "$GRIDSHOT/df3_gridhot_low.tga" ] \
            || [ ! -f "$GRIDSHOT/df3_gridhot_high.tga" ]; then
        report "the two halves of the split grid were not both photographed"
    else
        # THE BOUND IS TWO-SIDED, because "the same" is the claim and a
        # one-sided bound is satisfied by any large enough difference in the
        # other direction.
        if ! python3 "$HERE/tga_mean_delta.py" \
                "$GRIDSHOT/df3_gridhot_high.tga" "$GRIDSHOT/df3_gridhot_low.tga" \
                "$GRIDBOX" l --min -1 --max 1 --light; then
            report "the two halves of the hot light grid light the model \
differently, and after R_ColorShiftLightingBytes they cannot: both records \
normalise to the same three bytes. Either the fixture is no longer over the \
overbright break, or the grid found somewhere to keep the brightness - see the \
note above, which says what to do if it is the second"
        fi
    fi

    # AND THE LOADER SAID SO, which is the half of this that needs no picture.
    #
    # This is what makes the lane's own fixture falsifiable. A grid that quietly
    # stopped being hot would give two frames that agree for the dullest reason
    # there is - both halves under the break, both unscaled, and the split
    # simply too small to see - and the check above would pass on it. Every cell
    # of both records here is over the break, so the loader has to say 100.0%
    # twice: once for ambient and once for directed.
    #
    # NOT PINNED TO A CELL COUNT, and that is a lesson this file has already
    # paid for once. The grid-shift check further down said "four cells",
    # which was the ordinary fixture's grid, and it went red on the fog lane
    # because that lane's fixture has a different one. A percentage is a
    # property of the fixture's light; a count is a property of the room's
    # size.
    #
    # It is also the only place in the tree that can produce this line: every
    # other map the bench loads has a grid under the break, which reads 0.0%.
    hotshift=$( grep -c '100.0% did not fit the overbright shift' \
        "$RUN/run.log" || true )
    if [ "$hotshift" -ne 2 ]; then
        report "the hot grid's two shift lines - ambient and directed - read \
100.0% $hotshift time(s) and have to read it twice. Fewer means the fixture is \
no longer over the overbright break, so the frames above agree because there \
is nothing to disagree about"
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
    require 'Wrote screenshots/df3_loaded.tga'

    # The save has to have been written, and written with something in it. An
    # empty or missing file would still let the load print nothing and carry on,
    # which is exactly what happened while the serialiser was multiplayer's.
    #
    # No picture of a save, in either game: owner's decision of 23 September,
    # save format 17. The menus have no box for one and the save no chunk.
    forbid 'save thumbnail'

    # WHAT SURVIVED THE ROUND TRIP, IN TWO COUNTS AND NEITHER ASSERTED YET.
    #
    # The script says one line, waits six seconds, and says another. The save is
    # taken inside that wait. Three outcomes, and they are told apart by the
    # FIRST count rather than by the second:
    #
    #   BEFORE 1, AFTER 1   the sequencer was restored: the queued statement
    #                       came back with its timer and fired once
    #   BEFORE 2, AFTER 1   the load re-spawned the map and ran the script from
    #                       the top. The second line is there for the wrong
    #                       reason, and a presence check would have called that
    #                       a pass
    #   BEFORE 1, AFTER 0   the pending statement was lost. That is a defect,
    #                       and it is the one this lane is for
    #
    # MEASURED ON BOTH GAMES AND NOW ASSERTED: TWO and one, and the two is not a
    # fault. A load does both things at once.
    #
    #   23:26:22  BEFORE [1100]   the map spawns, its script starts
    #   23:26:43  BEFORE [1100]   the load re-spawns the map, the script starts
    #                             again on a clock that starts again
    #   23:26:59  AFTER [31150]   the RESTORED statement fires
    #
    # The third line is the one that matters and the clocks prove whose it is.
    # Thirty thousand milliseconds of sequencer time separate it from a first
    # line that was printed SIXTEEN seconds of wall time earlier - so it cannot
    # belong to the script that had just restarted, which would need thirty. It
    # belongs to the task that was saved thirteen and a half seconds into its
    # wait and came back owing the remaining sixteen and a half.
    #
    # THE WINDOW IS THE DISCRIMINATOR AND IT IS CHOSEN, NOT INHERITED. The wait
    # after the load is 1400 units - about twenty-three seconds - which is
    # longer than the sixteen and a half a restored task needs and shorter than
    # the thirty a re-run needs. Under the mutation that stops the pending tasks
    # being written, the second line does not arrive at all inside it, and that
    # is what makes this a check.
    #
    # WHAT IS FRAGILE ABOUT IT, said plainly rather than discovered later: the
    # sixteen and a half is thirty minus however long the map takes to become
    # ready, and that is the settle step. A machine that settles much faster
    # leaves a restored task owing more than twenty-three seconds and this goes
    # red for a reason that is not a defect. The number to change then is the
    # window, and the note above says what it has to sit between.
    #
    # It took four runs to get here and the first three each looked like an
    # answer: zero and zero was the trace being off, one and one was the save
    # landing after the script had finished, and one and one again was a load
    # that never happened - which turned out to be a real defect in the engine
    # and is fixed in this same commit.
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

    SAVE="$RUN/home/$HOME_DATA_NAME/saves/df3_save.sav"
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
        #
        # The size above wobbles: two runs of one build have given 33459 and
        # 33461, and two more gave one size with two different hashes. So it is
        # worth writing down and worth nothing as a check. The engine's own line
        # is deterministic - how many animation sets went into the file, under
        # what ceiling, and what one costs - and that is the number LIM-15 is
        # about.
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
#
# Until 7 September nothing on this bench asked Outcast how much of the zone it
# was using. zone_stats appeared in exactly one place, the save-leak lane, and
# that lane runs Academy. So the whole of the jo side was unmeasured - which
# would have been merely a gap, except that Outcast's interpreter allocated
# with malloc rather than from the zone (ICARUS_Malloc, with the zone call
# commented out above it), so the number would not have shown ICARUS even if
# somebody had asked.
#
# Both are fixed now, and this is the second half: one reading, every lane,
# both games, printed and not judged. It is not a bound. A bound needs a
# measurement first, and this is the measurement - the first the jo side has.
#
# AND THE TOTAL WAS THE WRONG NUMBER TO ASK FOR - gate c31 said so.
#
# The first version of this asked zone_stats, which prints one figure: the
# whole zone, about 109 MB. Mutation W then took the interpreter's allocator
# back out of the zone and the figure did not move - by 36 bytes, on 109
# million. The gate concluded "the allocations are not coming from the zone",
# and that conclusion was too strong: the fixture map runs NO icarus script at
# all (grep -c icarus on the lane's log: 0), so there was nothing of ICARUS in
# either reading. The mutation could not tell "not in the zone" from "nothing
# allocated", and a mutation that cannot tell those apart has no verdict to
# give.
#
# zone_details has been in the engine all along and prints a line per TAG. So
# the tag is what gets read, and the total comes with it because Z_Details_f
# calls Z_Stats_f at the end - which is also why the save-leak lane below is
# unaffected: still exactly one "The zone is using" line per ask.
if [ -f "$RUN/run.log" ]; then
    ZONE_INMAP=$(sed -n 's/.*The zone is using \([0-9][0-9]*\) bytes.*/\1/p' \
        "$RUN/run.log" | head -1)
    ZONE_ICARUS=$(sed -n 's/^.*[[:space:]]ICARUS[[:space:]][[:space:]]*\([0-9][0-9]*\)[[:space:]]*([[:space:]]*[0-9][0-9]*\.[0-9][0-9]MB) in .*/\1/p' \
        "$RUN/run.log" | head -1)

    # AND IT WAS NEVER ABSENT. THE READER NEVER MATCHED.
    #
    # This line used to be anchored "^ *ICARUS", and run.log puts a date and a
    # time in front of every line it holds, so it has never matched a real one
    # - not on df3_room, not anywhere. Every "ICARUS absent" this lane has ever
    # printed, and every "ICARUS 0" before that, was this pattern failing, not
    # the engine saying anything.
    #
    # It was found by making the check name the tags it could see, which it did
    # not use to do: the list came back holding ICARUS while the figure beside
    # it said absent, and the two cannot both be true. The count was right the
    # whole time because grep -c needs no anchor - which is exactly how the
    # blind half stayed invisible next to a working half.
    #
    # The pattern below assumes no prefix and tolerates any: the leading .* is
    # greedy and backtracks. Checked on four shapes and against five lines that
    # must not match, including a tag called MY_ICARUS and the interpreter's
    # own "ICARUS: set(...)" debug line.
    #
    # ABSENT IS NOT ZERO, and printing them as the same character cost a
    # published finding - REF-31, written into commit a401770 and wrong.
    #
    # Z_Details_f prints a line for a tag only when its block count is not
    # zero (z_memman_pc.cpp, "if (iThisCount)"). So a tag that allocated
    # nothing has NO LINE, sed returns the empty string, and "${ZONE_ICARUS:-0}"
    # turned that into the digit 0 - the same digit a real measured zero would
    # print. Every reader downstream, human and mutation alike, then had a
    # number it could not have.
    #
    # The word is "absent", and the tag count beside it says whether the block
    # itself was there: "absent" with twenty tags means ICARUS allocated
    # nothing, "absent" with none means zone_details never printed a breakdown.
    # Those are different failures and used to look identical.
    #
    # The second half of BEN-88 is not here and is not forgotten: this figure
    # is only worth reading on a map that RUNS a script. df3_room does not, so
    # "absent" is the correct answer there and no verdict may rest on it.
    # COUNTED UP TO THE SECOND ASK, not over the whole log. The block below
    # adds a second zone_details after the script lane, and counting the file
    # end to end would have silently doubled this figure - fifteen became
    # thirty the first time it ran - while the sentence around it still said
    # "the breakdown". A number whose meaning changes because somebody else
    # asked the same question twice is not a measurement.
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
#
# Everything above is a reading taken on df3_room, a map with no script, where
# "absent" is the right answer. This is the same reading taken after the script
# lane has run ten seconds of statements, and there "absent" is a fault: either
# the interpreter allocated nothing, which contradicts the lane's own screens,
# or zone_details did not answer, which means the figure the gate would have
# read is not a figure at all.
#
# THIS IS THE POINT OF BEN-88. The old line printed "${ZONE_ICARUS:-0}" and a
# missing tag came out as the digit 0 - the same digit a measured zero prints.
# A published finding was built on that and was wrong. Telling them apart is
# only half of it; the other half is asking somewhere the answer can differ.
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
        #
        # It failed the lane on absent, the lane went red, and the only thing
        # red about it was this line: smokescript is otherwise green on the
        # same tree. That is the wrong shape. BEN-88 asks for a REFUSED
        # VERDICT, not a failure - absent here is a fact about the engine, and
        # what must not happen is a gate quietly reading it as a number.
        #
        # THE TAG NAMES ARE PRINTED BESIDE IT, and that is not a convenience.
        #
        # The first run of this branch said ICARUS was absent after the script,
        # and I wrote that down as a fact about the engine - the interpreter
        # does not allocate from the zone. It was not a fact. The list printed
        # underneath it held ICARUS, and a figure that is absent from a tag
        # that is present is not a measurement, it is a broken reader. Which
        # it was: see the note above about the anchor.
        #
        # So the names stay, permanently and beside the figure, because they
        # are what contradicted it. A number with nothing next to it cannot be
        # caught being wrong.
        echo "df3: zone after the script, $GAME_ID: ICARUS ABSENT, $SCRIPT_TAGS tag line(s) - NO VERDICT MAY REST ON THIS FIGURE"
        # NOT ANCHORED AT THE START OF THE LINE, and the first version was.
        #
        # Z_Details_f's format is "%20s %9d (%2d.%02dMB) in %6d blocks", and a
        # pattern built from that string alone matches a line built from that
        # string alone - which is exactly what I tested it against, and it
        # passed, and it then printed nothing at all on the rig. run.log puts a
        # date and a time in front of every line, so "^ *" never matched. The
        # count beside it was right the whole time because grep -c needs no
        # anchor, so the lane said "15 tag line(s)" and named none of them.
        #
        # A FIXTURE BUILT FROM THE FORMAT STRING IS NOT THE ARTEFACT. The
        # leading .* is greedy and backtracks to the last identifier before the
        # size, so any prefix is tolerated and none is assumed. Checked against
        # four shapes - with and without the timestamp, a short tag and one of
        # the full twenty characters - and against three lines that must not
        # match: the zone total, the peak, and the rule of dashes.
        printf '%s\n' "$AFTER" \
            | sed -n 's/^.*[[:space:]]\([A-Za-z_][A-Za-z_0-9]*\)[[:space:]][[:space:]]*[0-9][0-9]*[[:space:]]*([[:space:]]*[0-9][0-9]*\.[0-9][0-9]MB) in .*/    tag present: \1/p' \
            | sort -u
    fi
fi

# AI-01: DID THE CHARACTER GET THERE?
#
# Three readings and they are three different findings, which is the whole
# reason the fixture prints twice rather than once:
#
#   neither line   the script never ran. Says nothing about navigation - the
#                  spawnscript did not fire, or the trace is off, or the NPC
#                  never spawned. A verdict about pathing may NOT rest on it.
#   START only     the script ran and the character did not arrive. THAT is the
#                  navigation reading, and it is the one this lane exists for.
#   both           he arrived, inside the budget.
#
# THE FIRST GREEN RUN OF THIS IS NOT EVIDENCE THAT THE LANE WORKS, and it is
# worth saying here rather than in a commit message nobody re-reads. A lane that
# cannot fail is not a lane: this one has to be seen printing START-only against
# a fixture built to deny the character a path - the obvious mutation is to
# stretch the waypoint chain until the trace between two nodes fails, which
# breaks the graph without touching a line of engine code.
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
    else
        echo "df3: navigation, $GAME_ID: the character reached his navgoal (START $NAV_START, ARRIVED $NAV_ARRIVED)"
    fi
fi

# THE ZONE AFTER EACH OF THREE LOADS OF ONE SAVE - SAV-14.
#
# Four readings: one before the save, and one after each load. TWO things are
# asserted about them, and the second one is here because the first one alone
# let a deliberate megabyte through.
#
#   THE DRIFT: reading four minus reading two. A leak that SURVIVES the level
#   being torn down adds the same amount every load, so the three readings after
#   the loads walk upwards.
#
#   THE STEP: reading two minus reading one. A leak that does NOT survive the
#   teardown does not walk anywhere - it PLATEAUS, because the previous load's
#   copy is freed as the next load's is made, and exactly one is outstanding at
#   any moment. The drift stays flat and the whole leak sits in this one step.
#
# GATE c23 IS WHY THE SECOND ONE EXISTS. Mutation U puts a deliberate
# gi.Malloc( 1 MiB, TAG_G_ALLOC ) in ReadLevelLocals, and the paragraph that
# used to stand here said the tolerance was "128 times SMALLER than the
# deliberate one-megabyte leak", so "the case it exists for is caught with room
# to spare". It was not caught at all. The lane came back GREEN:
#
#     before 109510266, after load 1 110561316, load 2 110563170, load 3 110565023
#     grew 1854 then 1853 byte(s) per load        <- identical to the baseline
#
# The megabyte is entirely in the first step and the per-load increments do not
# move by a byte, because TAG_G_ALLOC is released wholesale when the level goes
# down. The lane was watching the one span the leak could not be in.
#
# THE ASSUMPTION THAT FAILED, NAMED: "a leak in the load path adds the same
# amount every time". A tagged allocation freed by tag on teardown does not.
#
# THE TOLERANCE IS NO LONGER A GUESS. It was 65536 bytes, said out loud here to
# be a guess, and the first run of this lane - gate c21, third attempt - printed
# the four numbers that replace it:
#
#     zone before the save 109510230,
#     after load 1 109512704, after load 2 109514558, after load 3 109516411
#
# So the drift this lane actually measures is 3707 bytes across two loads, and
# the per-load increments are 1854 and 1853. The old number was eighteen times
# wider than the thing it was watching.
#
# It is 8192 now, and both ends of that are named rather than felt: it is 2.2
# times the measured drift, so ordinary variation between two loads does not
# turn it red, and anything that walks upwards faster than that is not
# variation. A bound with a ruler on each side is a bound; a bound with a ruler
# on neither is a wish.
#
# THE STEP HAS ITS OWN RULER, and it is a better one than the drift's: the step
# from before the save to the first load measured 2474 bytes in gate c21 and
# 2474 bytes again in gate c23 - the SAME NUMBER TO THE BYTE, on two runs a day
# apart. It is bounded at 8192 as well, 3.3 times the measurement, and the
# megabyte the mutation puts in is 128 times over it.
#
# AND THE INCREMENTS ARE PRINTED, not only the total. 1854 then 1853 is not
# noise - noise does not repeat to within one byte - it is a leak too small to
# fail this lane and too regular to be anything else. Printing it is how the
# next person finds it without re-running anything.
# THE OVERLAY IS ON SCREEN, and this is the check UI-89 was written against.
#
# WHAT IS LOOKED FOR. The highlight under the cursor is one flat colour that
# nothing else in this fixture paints - the same bargain the RmlUi document
# lane makes two thousand lines up, and for the same reason: a flat fill at an
# exact value is easy to demand and impossible to satisfy by accident. It is
# asked for through tone_ui because everything the interface paints goes
# through the tone mapping before it reaches a Targa, and asking for the
# authored value would be asking for a colour that is never written.
#
# AND WHERE IT IS, separately. A highlight somewhere in the frame proves the
# document drew; a highlight in the bottom middle proves it drew where the
# overlay lives. The first without the second passed once in this bench's
# history with a box at the wrong scale, which is why they are two checks.
if [ "${DF3_SMOKE_SELECT:-0}" = "1" ]; then
    SELSHOT="$RUN/home/$HOME_DATA_NAME/screenshots/df3_select.tga"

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
        #
        # Both bounds and both sentences are in zone_bounds.py, which carries
        # the four numbers of every gate that ever printed them - the baseline,
        # and mutation U's, the set that walked past the old single bound. Its
        # --check turns that history into a test costing milliseconds, so the
        # next person who touches a threshold finds out here rather than four
        # minutes into a lane.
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
# A world view with a head-up display over it has hundreds of distinct colours;
# two would mean the renderer presented the clear colour and cgame drew nothing,
# which is what every failure on this path has looked like.
#
# On a retail map the shot is df3_wiped, which is the same statement about the
# same thing: that run never loads the fixture's second room, so there is no
# df3_inmap to count colours in.
# Without the display (smokemanifest, see HUD_EXPECTED) the world alone is
# what is left, and two colours is the same "something was drawn" every other
# frame without a display is held to.
if [ -z "${DF3_SMOKE_CDPATH:-}" ] && [ "$HUD_EXPECTED" = "0" ]; then
    SHOTS+=( "df3_inmap 2" )
elif [ -z "${DF3_SMOKE_CDPATH:-}" ]; then
    SHOTS+=( "df3_inmap 20" )
else
    SHOTS+=( "df3_wiped 20" )
fi
# THE PLAYER'S BLADE IS THE COLOUR THE SETTING NAMES.
#
# Outcast has had a saberColor field, a reader that turns six names into it and
# a cheat command that sets it since 2002, and no way for a player to choose:
# ClientSpawn read SABER_BLUE out of the source. Now it reads a setting, and the
# run sets that setting to purple on the command line.
#
# The NUMBER as well as the name, and that is the point of the line: the name is
# the setting read back, which a spawn that ignored it would print just as
# happily. Five is SABER_PURPLE - the sixth of six, counted from red - and it is
# what the blade is drawn from.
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
#
# Except when DF3_SMOKE_MAP has replaced the map the run loads: the truncated
# map is part of the fixture's own second-map sequence, and a run pointed at a
# different map never reaches it. Not a failure, just a check that does not
# apply - the same way the picture assertions step aside.
if [ -z "${DF3_SMOKE_MAP:-}" ] &&
   ! grep -q -- 'shorter than a BSP header' "$RUN/run.log"; then
    report "the deliberately broken map was not loaded and rejected, so the hunk was never cleared"
fi

if grep -qE 'Segmentation fault|signal SIGSEGV|SIGABRT' "$RUN/run.log"; then
    report "the engine died on a signal"
fi

# Checked from the log rather than from the exit code, because UndefinedBehavior
# Sanitizer prints and carries on by default: a build that reports on every frame
# still exits zero. This is what makes running the sanitizer build worth
# anything - building it and never running it checks nothing.
# The `|| true` on the line that PRINTS is not decoration. This script runs
# under set -e with pipefail, the condition above is a wider pattern than the
# detail below it, and grep exits non-zero when it matches nothing - so a run
# that detected a problem and then could not name it KILLED THE SCRIPT at that
# line. Every check after it is skipped, the closing "OK:" never prints, and
# what comes out looks like an ordinary failure with a truncated log.
#
# It is the same defect in both blocks, and it went unnoticed because a
# mismatch between the two patterns had never happened. It happens now: see
# the validation block below.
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
        # Error", the summary above it only extracts VUID- names, and a run whose
        # only complaint was unnamed announced that the layer had something to
        # say and then said nothing - and, under set -e, stopped.
        #
        # Not a hypothetical. With r_cubeMapping 1 every message is of that kind:
        # UNASSIGNED-CoreValidation-DrawState-InvalidImageLayout, no VUID number,
        # twelve of them, and the run died at the line above without printing one.
        if ! grep -qE 'VUID-' "$RUN/run.log"; then
            grep -E 'Validation Error|Validation Warning' "$RUN/run.log" \
                | cut -c1-200 | sort -u | head -10 || true
        fi
    else
        # Said out loud, because until now a clean run under the layer and a run
        # where the layer never attached printed the same thing: nothing.
        echo "  (validation layer on, no complaints)"
    fi
elif [ "${DF3_SMOKE_NO_VALIDATION:-0}" = "1" ]; then
    echo "  (validation switched off by DF3_SMOKE_NO_VALIDATION)"
else
    echo "  (no validation layer installed, Vulkan usage not checked)"
fi

# Two screenshots: the menu, and the console over it. The console frame is the
# text check - the fixture ships a distance field atlas, so the console draws a
# page of real glyphs, and a page of antialiased text has hundreds of distinct
# greys in it where an empty panel has a handful.
#
# It has already earned its place twice over: a null dereference in the console
# draw path, and a fragment shader that sampled a descriptor set nobody had
# written, which on this software rasteriser is a segfault inside the JIT
# several frames after anything to do with fonts.
for pair in "${SHOTS[@]}"; do
    [ "${DF3_SMOKE_PLAIN:-0}" = "1" ] && break
    set -- $pair
    name="$1"
    want="$2"
    SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/$name.tga"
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
#
# DF3_SMOKE_PLAIN turns off the sky, the interface, the third-person camera and
# the view bob, which is what makes two runs comparable pixel for pixel. It also
# steps around every loop above, and until this block there was nothing left in
# the run that looked at a scene frame at all. A plain run could therefore write
# five files the engine had drawn nothing into and report success.
#
# It did. See the note on SETTLE. The thresholds up there are tuned for a frame
# with a head-up display over it and mean nothing here, but the floor does not
# need tuning: a scene frame that drew has a floor and a wall in it, and one
# that did not is a single flat colour. Two is enough to tell them apart, and
# two is all this claims to check.
if [ "${DF3_SMOKE_PLAIN:-0}" = "1" ]; then
    for name in df3_smoke df3_wiped df3_inmap; do
        SHOT="$RUN/home/$HOME_DATA_NAME/screenshots/$name.tga"
        [ -f "$SHOT" ] || continue
        if ! python3 "$HERE/tga_is_a_picture.py" "$SHOT" 2 >/dev/null; then
            report "$name.tga is one flat colour - the scene never drew"
        fi
    done
fi

# What the interface painted, not just how varied the frame is.
#
# The count above cannot tell who drew what, and that mattered: the in-game
# frame used to pass on 242 distinct colours, of which nearly two hundred were
# console notify text fading at the top of the screen. The run now sets
# con_notifytime 0 - so the frames measure the game rather than the console -
# and the same frame has 51. A count alone would have gone on passing with the
# head-up display drawing nothing.
#
# THESE TWO RECTANGLES WERE NEVER THE HEAD-UP DISPLAY, and that is why the
# check goes rather than being repointed at a new colour.
#
# What it counted was the FIXTURE's ui/df3_hud.menu: lefthud, a flat 0.8 0.2 0.2
# fill, and righthud, a flat 0.2 0.4 0.8 one - two boxes that existed to make
# the game's lookup path run, painted by the layout service out of a menu file.
# The note in that fixture says so in its first line. It was a good check while
# the display was the game asking a menu file where to put things.
#
# UI-90 deleted the service and the file it read. Nothing paints those boxes any
# more, so this went red on every lane that loads a map - and the display it was
# named after was in the frame the whole time: HEALTH 100, ARMOR 100, the sabre
# style and the force count, drawn by rml/hud.rml out of the player state. The
# check was measuring the scaffolding and reporting the building missing.
#
# ITS REPLACEMENT IS ALREADY ABOVE and was written for exactly this moment: the
# DF3HUD trace, in three arms, which reads what the display COMMITTED TO DRAWING
# rather than what colour it came out. The note beside it says why - "pixels are
# exactly what a redesign is allowed to change. So the whole instrument would
# have gone out with the art it was measuring, on the commit where it was needed
# most." This is that commit, and the instrument is still here.
#
# THE LIST GOES WITH IT. HUD_SHOTS existed only to feed this loop, and it
# carried a branch of its own - the colour check was Academy's, because Outcast
# drew its display out of gfx/hud/* rather than through the two menus this
# fixture provided, so the fills were never in its frame. Both games draw the
# same document now, and the trace above asks both the same question.

# WHERE THE PICTURE IS, and this check lost its subject with the old interface.
#
# It ran on the two front-menu screenshots and asked three things of them: that
# the fitted 640x480 frame starts and ends where the arithmetic says, that
# everything outside it is black because the client fills it, and - the half
# that mattered most - that the content INSIDE the frame differs from what is
# outside, because a screen laid out against the window instead of against the
# frame makes those two the same. It caught a splash stretched across the
# window, bars that were grey rather than black, and a menu model positioned
# against the window while its menu was positioned against the frame.
#
# All three were questions about a 640x480 interface fitted into a window with
# black beside it. The front screen is not that any more: it is a document laid
# out in the window's own shape, edge to edge, deliberately - see the note on
# SPACE2D_SCREEN in CL_RmlFrame and UI-25. Inside and outside the old frame are
# now the same colour because they are the same page, which is the state this
# check was written to fail on.
#
# NOT REPLACED, AND SAID SO. tga_frame_geometry.py is kept - it is the only
# thing that can measure the fitted mapping - and the fitted frame is still what
# the head-up display and a video are drawn into. What is missing is a lane that
# photographs one of those with the margins visible; the cutscene lane comes
# closest, checking the letterbox bar rather than the margins. Written down as a
# blind spot rather than removed quietly.

# The fall, out of the trace, and the jump after it.
#
# The fall is the measurement: how long it took, in simulated milliseconds, to
# drop a distance the room fixes. Nothing is pressed during it, so the only
# thing that can change the answer is the size of the integration step - which
# is the whole question. The first airborne run of frames after the trace opens
# is the fall; everything after it belongs to the jump.
#
# The jump only gates, and only on "he left the ground". How high is not gated
# and must not be: it is measured through force jump, which keeps assigning the
# vertical velocity for as long as the key is held, and the key is held for a
# number of frames rather than milliseconds. See stage_move in tools/ci/local.sh.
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

            # 1023 is ENTITYNUM_NONE: no ground under him.
            if ( !fallDone ) {
                if ( ground == 1023 ) { fallMs += msec; fallSteps++; impact = vz }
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
        # HE LEFT THE GROUND, and that is all the COUNT is asked for.
        #
        # It used to want ten airborne steps, and a step is a server frame - so
        # what the number really measured was how many frames the machine got
        # through in the half second of the fall. Measured on the same build:
        # twelve here, ten here again, and eight on the user's machine, which
        # failed while CI passed. The instrument was reading the load average,
        # which is the same defect the shield lane had and the script lane after
        # it.
        if [ "$MOVE_FALLSTEPS" -lt 2 ]; then
            report "the player did not fall: $MOVE_FALLSTEPS airborne step(s)"
        fi
        # AND HE ACCELERATED UNDER GRAVITY, which is the part that was worth
        # asserting all along and does not depend on the sampling.
        #
        # He is dropped from an origin of 200 onto a floor at about -40, so he
        # falls a little under 240 units; at the game's gravity of 800 that is
        # sqrt( 2 * 800 * 240 ) = 620 units a second at the bottom. The last
        # sample is taken some tens of milliseconds before he lands, so what
        # comes back is a little under it: measured 590, 594 and 598 on three
        # runs - a spread of eight where the step count's was four.
        #
        # The band is wide on purpose. What it is here to catch is a fall at the
        # wrong gravity, a fall from the wrong height, and a player who was
        # teleported down rather than dropped - all of which land far outside
        # it, and none of which the count could see.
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
    #
    # Com_Error with ERR_DROP prints "ERROR: <message>" between two rows of
    # asterisks and then the engine CARRIES ON: it drops to the console, the
    # config's next command runs, a map loads, and forty lines later the reason
    # has scrolled out of reach. The tail below then shows a healthy-looking
    # run that happens to be missing something.
    #
    # Not a hypothetical. Gate c20 had a mutation whose whole point was that the
    # load must stop by NAMING a field it had range-checked; the check read the
    # lane's output, the lane printed the tail, and the tail was the run that
    # came afterwards. The mutation was seen to fail and the reason was not, so
    # it proved less than it was written to prove.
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
