#!/usr/bin/env python3
"""Measure the engine-to-game interface, and keep it from growing back.

The engine is the lower layer. Every include that points from it up into the
gamecode is a place the two cannot be separated, and section 9 of the backlog -
one game's code per directory - is blocked until that set is small enough to
name. check_layering.py already refuses new violations; this asks the other
question, which is how much gamecode the engine can see through the ones it
still has.

That is not the number of include sites. A header nobody includes directly but
which arrives through two others is just as much a part of the interface, so
this walks includes transitively from every engine-to-game edge and adds up the
lines of everything reachable.

Measured that way the interface was 13,139 lines through 13 include sites when
this was first counted. Most of it came through two files that included the
whole gamecode to reach one header apiece.

The ceiling below is a ratchet, like the layering baseline: lower it when the
number drops, never raise it. Raising it is a decision about the shape of the
tree and belongs in a commit message, not in a passing build.

Usage:
    tools/ci/check_interface.py [--list] [root]
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

# Lower this when it drops. See the note above before touching it.
#
# It has been raised once, from 933 to 983, and the fifty lines are
# src/engine/api/anim_names.h. The engine's menu code resolves animation names out of
# .menu files and out of animation.cfg, with no game module loaded, so the table
# of names is a contract between the assets and everyone rather than a detail of
# a game. The alternative measured at the time was to move the whole vocabulary
# - the enums, the tables and the per-game animation_t - which would have put
# the ceiling near 8,800 and left it guarding nothing.
#
# The count also went from three include sites to six in the same commit,
# because code/ui joined ENGINE below. It was always compiled into both engines;
# the gate had simply been told it was gamecode.
#
# Down to 980 with the three Outcast-only entries in ui_public.h made
# unconditional: three #ifdef/#endif pairs left the file and the entries stayed.
# The interface got SMALLER by having one shape instead of two, which is the
# argument for the whole single-binary exercise in miniature.
#
# Up to 1115, and the 135 lines are src/engine/api/datapad.h. This is the second raise
# and it is the kind the ceiling is for: a contract added on purpose, in the
# place contracts go, in exchange for something bigger leaving.
#
# What it buys: the datapad screen. It is the one screen whose CONTENTS the
# engine did not have - objectives live in the game module and nothing else can
# see them - so it was drawn by the client game through five entry points that
# each painted a page. Those five are what these 135 lines replace. The engine
# lays the screen out itself now, from data, like every other screen.
#
# What it does NOT buy is a second way in. The header is a struct and four
# limits; it declares no function, includes only q_shared.h, and neither side
# can reach anything through it. That is the test a contract has to pass to be
# here, and it is why the alternative - letting the client include something of
# the game's to find out what an objective is - would have cost thousands of
# lines rather than a hundred and thirty-five.
#
# Up to 1178, and the 63 lines are src/engine/api/loadout.h. Third raise, same kind,
# same test passed: a struct, no functions, nothing reachable through it.
#
# What it buys is bigger than the datapad's. Two screens in the old interface -
# Force allocation and the equipment briefing - edit the player by reaching into
# the GAME'S OWN MEMORY from the engine's side:
#
#     client_t *cl = &svs.clients[0];
#     pState = cl->gentity->client;
#     pState->forcePowerLevel[power]++;
#
# Ten places do that in ui_main.cpp, and the equipment screen does the same to
# stats[STAT_WEAPONS], ammo[] and inventory[]. Sixty-three lines of contract in
# exchange for an interface that does not have to be respected because it can be
# stepped over is the trade this ceiling exists to allow.
#
# DOWN TO 1020, and this one is not a raise. code/ui is gone: the ten places
# that reached into the game's memory went with it, ui_public.h no longer
# declares anything, and the contract is smaller than it was before the datapad
# was written. Lowered rather than left, because a ceiling that is not tight is
# not a ratchet.
#
# Up by 77 lines for src/engine/api/hud.h (UI-97): pure POD hudState_t pull
# contract replacing the 6 STAT_HUD_* hacks in playerState_t::stats[] and the
# cgame->server "selcursor" command round-trip, unblocking UI-68/72/22/19/94.
# REF-06: Moved cgameExport_t into cg_public.h and trimmed remaining JA/JO fields/comments (352 -> 333).
# M0: Added pure-POD EF tactical telemetry to hud.h/datapad.h and CG_R_EXTINGUISH_SCREEN_LIGHT to cg_public.h (333 -> 402).
# M5: Removed obsolete JA fields from hud.h (402 -> 394).
# ARCH-03: Removed dead snapshot_s struct from cg_public.h (394 -> 356).
# UX-01: Replaced dead JA select/bacta/turretOverlay fields in hud.h with Wave 3 visor telemetry (356 -> 343).
CEILING = 343

# REPO-01: "shared" became src/core (q_math & co.) and src/platform.
ENGINE = ("src/core", "src/server", "src/client", "src/audio", "src/ui", "src/platform")
# src/engine/api is counted on the game side on purpose. It is the contract - the
# three headers both sides include - and moving it out of the gamecode is what
# let the layering gate stop calling those three includes violations. If it were
# also dropped from this count the number would fall to zero and the gate would
# be measuring nothing, which is bookkeeping rather than progress. The question
# here has not changed: how much of the game side can the engine see.
GAME = ("src/engine/api", "src/game/sim")

# ARCH-04: Strict allowlist replacing the old blanket EXEMPT on src/server/hz_server.cpp.
# hz_server.cpp may ONLY include the single C ABI header src/game/sim/sim_public.h
# (which itself may only transitively pull sim_legacy_types.h and surfaceflags.h).
# Any other include from hz_server.cpp into src/game/sim/ or src/engine/api/ fails this gate.
HOST_BRIDGE_ALLOWLIST: dict[str, set[str]] = {
    "src/server/hz_server.cpp": {"src/game/sim/sim_public.h"},
}
HOST_BRIDGE_TRANSITIVE_ALLOWLIST: set[str] = {
    "src/game/sim/sim_public.h",
    "src/game/sim/sim_legacy_types.h",
    "src/game/sim/surfaceflags.h",
}

INCLUDE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)
SOURCE_SUFFIXES = {".cpp", ".c", ".h"}


def resolve(root: Path, include: str, origin: Path) -> Path | None:
    """Where an #include lands, by the include paths the build actually sets."""
    for base in (origin.parent, root, root / "src", root / "src/game/sim"):
        candidate = (base / include)
        if candidate.is_file():
            return candidate.resolve().relative_to(root.resolve())
    return None


def is_game(path: Path) -> bool:
    return path.as_posix().startswith(GAME)


def main() -> int:
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    show = "--list" in sys.argv
    root = Path(args[0] if args else ".")

    if not (root / "src" / "core" / "q_shared.h").is_file():
        print("run this from the top of the repository", file=sys.stderr)
        return 2

    edges: list[tuple[str, str]] = []
    bridge_edges: list[tuple[str, str]] = []
    bridge_violations: list[str] = []
    files_checked = 0
    for directory in ENGINE:
        for path in (root / directory).rglob("*"):
            if path.suffix not in SOURCE_SUFFIXES or not path.is_file():
                continue
            files_checked += 1
            rel = path.resolve().relative_to(root.resolve()).as_posix()
            allowed_bridge = HOST_BRIDGE_ALLOWLIST.get(rel)
            for include in INCLUDE.findall(path.read_text(errors="replace")):
                target = resolve(root, include, path)
                if target and is_game(target):
                    target_rel = target.as_posix()
                    if allowed_bridge is not None:
                        if target_rel in allowed_bridge:
                            bridge_edges.append((rel, target_rel))
                        else:
                            bridge_violations.append(
                                f"{rel} -> {target_rel} (only {', '.join(sorted(allowed_bridge))} allowed)"
                            )
                    else:
                        edges.append((rel, target_rel))

    if files_checked < 10:
        print(f"check_interface: only {files_checked} engine file(s) scanned (expected >= 10)",
              file=sys.stderr)
        return 1

    # Verify host bridge headers themselves never pull internal src/game/sim/*.h files.
    bridge_seen: set[str] = set()
    bridge_queue = [Path(target) for _, target in bridge_edges]
    while bridge_queue:
        bpath = bridge_queue.pop()
        bkey = bpath.as_posix()
        if bkey in bridge_seen:
            continue
        bridge_seen.add(bkey)
        if bkey not in HOST_BRIDGE_TRANSITIVE_ALLOWLIST:
            bridge_violations.append(
                f"host bridge header transitively includes disallowed game header: {bkey}"
            )
            continue
        btext = (root / bpath).read_text(errors="replace")
        for include in INCLUDE.findall(btext):
            target = resolve(root, include, root / bpath)
            if target and is_game(target) and target.as_posix() not in bridge_seen:
                bridge_queue.append(target)

    if bridge_violations:
        print("error: disallowed host-bridge include(s) into game layer:", file=sys.stderr)
        for v in sorted(set(bridge_violations)):
            print(f"  {v}", file=sys.stderr)
        return 1

    reachable: dict[str, int] = {}
    queue = [Path(target) for _, target in edges]
    while queue:
        path = queue.pop()
        key = path.as_posix()
        if key in reachable:
            continue
        text = (root / path).read_text(errors="replace")
        reachable[key] = len(text.splitlines())
        for include in INCLUDE.findall(text):
            target = resolve(root, include, root / path)
            if target and is_game(target) and target.as_posix() not in reachable:
                queue.append(target)

    total = sum(reachable.values())

    if show or total > CEILING:
        for source, target in sorted(set(edges)):
            print(f"  {source} -> {target}")
        print()
        for path in sorted(reachable, key=lambda p: -reachable[p]):
            print(f"  {reachable[path]:6d}  {path}")
        print()

    print(f"{len(set(edges))} include site(s) from the engine into the game, "
          f"{len(reachable)} header(s) reachable, {total} lines")

    if total > CEILING:
        print()
        print(f"error: the interface is {total} lines and the ceiling is {CEILING}.")
        print("Something the engine includes now reaches further into the gamecode")
        print("than it did. Either take the edge out or say why the ceiling moves.")
        return 1

    if total < CEILING:
        print(f"the ceiling is {CEILING}; lower it to {total} to lock this in")

    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
