#!/usr/bin/env python3
"""Layer dependencies: which direction an include may point.

    game/  ->  render/  ->  engine/  ->  platform/
      \\-------------------> engine/

    api/ sits across the engine/game line rather than on either side of it, and
    everyone may include it. It is three headers - g_public.h, cg_public.h,
    ui_public.h - and the rule for what may go there is in src/engine/api/README.md.
    Because it is a layer of its own, an engine file that includes the gamecode
    is now a violation with nowhere to hide: the baseline no longer has an entry
    for the three that used to be legitimate.

The renderer must not include game headers. The engine must not include
renderer or game headers. Removing the DLL boundary removes the compiler's
help here, so this check replaces it.

Layers are expressed as directory globs because the tree still carries the
historical OpenJK layout; update LAYERS as the phase-2 reorganisation lands.

Usage:
    tools/ci/check_layering.py [--list] [root]
Exit code 1 on the first violation set.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

# A build tree beside the source is not the source. .gitignore says "/build*/",
# so the directory is called build, or build-msvc, or build-san; what is inside
# it is fetched dependencies with their own rules and their own upstream. A
# prefix rather than a name, because the name is not fixed - and this was found
# by a full sweep on a machine that has one and a sandbox that does not.
IGNORED_PREFIXES = ("build", "cmake-build", "third_party", ".git", "out",
                    "node_modules", "__pycache__")


def in_build_tree(path, root) -> bool:
    rel = path.relative_to(root)
    return any(part.startswith(IGNORED_PREFIXES) for part in rel.parts[:-1])



# Layer name -> path prefixes that belong to it. Order matters: more specific
# prefixes (e.g. asset's dfscript.* inside src/core) must come before "core".
LAYERS: dict[str, tuple[str, ...]] = {
    "platform": ("src/platform/sys", "src/platform/sdl", "src/platform/openal"),
    "asset": ("src/asset", "src/core/dfscript.h", "src/core/dfscript.cpp"),
    # FX-18: shared engine-agnostic effects core (DF1/DF2/DF3; zero engine/game deps).
    "dffx": ("src/dffx",),
    # PHY-11: engine-agnostic JoltPhysics wrapper (depends only on asset headers).
    "physics": ("src/physics",),
    "core": ("src/core",),
    # REPO-01: code/client split into src/client, src/audio (snd_*) and
    # src/ui (cl_rml*). All three remain "engine" so cross-layer edges stay visible.
    "game_host": ("src/server/hz_",),
    "engine": ("src/server", "src/client", "src/audio", "src/ui"),
    "api": ("src/engine/api",),
    "render": ("src/render/vulkan", "src/render/common"),
    "game": ("src/game/cgame", "src/game/fgame"),
}

# What each layer is allowed to include from (itself always allowed).
ALLOWED: dict[str, set[str]] = {
    "platform": {"core", "asset"},
    "asset": set(),
    "dffx": {"asset"},
    "physics": {"asset"},
    "core": {"platform", "asset"},
    "game_host": {"asset", "physics", "dffx", "api", "game"},
    "engine": {"core", "platform", "api", "asset", "physics", "game_host"},
    "api": {"core", "engine", "platform", "asset"},
    "render": {"core", "engine", "platform", "api", "asset", "dffx"},
    "game": {"render", "core", "engine", "platform", "api", "asset", "dffx", "physics", "game_host"},
}

# Known violations we inherit and are paying down. Every entry must name the
# phase that removes it, so this list can only shrink.
KNOWN_DEBT: set[tuple[str, str]] = set()

# src/core/safe/files.cpp includes sim/g_shared.h strictly under #ifdef DF3_GAME_MODULE
# (when compiled into df3game rather than the engine); matches check_interface.py EXEMPT.
EXEMPT_INCLUDES: set[tuple[str, str]] = {
    ("src/core/safe/files.cpp", "sim/g_shared.h"),
}

# The tree starts with 44 inherited violations (see the project's OpenJK audit roadmap
# section 6.5). Gating on zero from day one would just mean disabling the check,
# so this is a ratchet: the baseline may shrink, never grow.
BASELINE_FILE = Path(__file__).with_name("layering_baseline.txt")

INCLUDE_RE = re.compile(rb'^\s*#\s*include\s*[<"]([^">]+)[">]', re.MULTILINE)
SUFFIXES = {".c", ".cpp", ".cc", ".h", ".hpp", ".inl"}


def layer_of(path: Path, root: Path) -> str | None:
    try:
        rel = path.relative_to(root).as_posix()
    except ValueError:
        return None
    for layer, prefixes in LAYERS.items():
        if any(rel.startswith(p) for p in prefixes):
            return layer
    return None


def resolve(include: str, source: Path, root: Path) -> Path | None:
    """Resolve an #include the way the compiler would, best effort."""
    candidate = (source.parent / include).resolve()
    if candidate.is_file():
        return candidate
    # src/game/ja and src/game/jo are on this list because a file compiled into both
    # game libraries writes "game/g_shared.h" and means a different file each
    # time. Without them that include resolves to nothing and the edge stops
    # being counted - which is not the same as it going away, and pocketing it
    # silently when the gamecode moved out of code/ would have been exactly the
    # sort of quiet gate this check exists to prevent.
    # REPO-01: code/ and shared/ were two include roots and are one now, src/.
    for base in (root, root / "src", root / "src/game/fgame", root / "src/game/fgame/game", root / "src/game/fgame/shared"):
        candidate = (base / include).resolve()
        if candidate.is_file():
            return candidate
    return None


def violation_key(entry: str) -> tuple[str, str]:
    """A violation is a file and an include, not a position in a file.

    Entries are formatted "path:line: src -> dst  (#include "x")". Keying on
    the whole string would make every edit above an inherited violation look
    like a new one.
    """
    path = entry.split(":", 1)[0]
    include = entry.split("#include", 1)[1].strip() if "#include" in entry else entry
    return (path, include)


def main(argv: list[str]) -> int:
    args = [a for a in argv[1:] if not a.startswith("--")]
    root = Path(args[0] if args else ".").resolve()

    if "--list" in argv:
        for layer, prefixes in LAYERS.items():
            allowed = ", ".join(sorted(ALLOWED[layer])) or "(nothing)"
            print(f"{layer:9s} <- {allowed}\n           dirs: {', '.join(prefixes)}")
        return 0

    violations: list[str] = []
    debt_hits = 0
    checked = 0

    for path in sorted(root.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in SUFFIXES:
            continue
        if in_build_tree(path, root):
            continue
        src_layer = layer_of(path, root)
        if src_layer is None:
            continue
        checked += 1
        data = path.read_bytes()
        for match in INCLUDE_RE.finditer(data):
            include = match.group(1).decode("ascii", "replace")
            target = resolve(include, path, root)
            if target is None:
                continue
            dst_layer = layer_of(target, root)
            if dst_layer is None or dst_layer == src_layer:
                continue
            if dst_layer in ALLOWED[src_layer]:
                continue
            if (src_layer, dst_layer) in KNOWN_DEBT:
                debt_hits += 1
                continue
            line = data[: match.start()].count(b"\n") + 1
            rel = path.relative_to(root).as_posix()
            if (rel, include) in EXEMPT_INCLUDES:
                continue
            violations.append(f"{rel}:{line}: {src_layer} -> {dst_layer}  (#include \"{include}\")")

    print(f"checked {checked} file(s) across {len(LAYERS)} layer(s)")
    if checked < 100:
        print(f"FAILED: only {checked} file(s) scanned (expected >= 100)")
        return 1
    if debt_hits:
        print(f"note: {debt_hits} include(s) matched KNOWN_DEBT and were allowed")

    current = set(violations)

    # Identity is the file and what it includes - never the line number. Adding
    # a field to a struct in q_shared.h shifted three inherited violations six
    # lines down and the ratchet reported them as new, which is a gate crying
    # wolf at the exact moment someone is least able to tell. The line is still
    # printed, because it is useful; it just does not decide whether two entries
    # are the same violation.

    if "--write-baseline" in argv:
        BASELINE_FILE.write_text(
            "# Inherited layer violations. This file may shrink, never grow.\n"
            "# Regenerate only when removing entries: tools/ci/check_layering.py --write-baseline\n"
            + "".join(f"{v}\n" for v in sorted(current))
        )
        print(f"wrote baseline: {len(current)} entry(ies) -> {BASELINE_FILE}")
        return 0

    baseline: set[str] = set()
    if BASELINE_FILE.is_file():
        baseline = {
            line.strip()
            for line in BASELINE_FILE.read_text().splitlines()
            if line.strip() and not line.startswith("#")
        }

    current_by_key = {violation_key(v): v for v in current}
    baseline_keys = {violation_key(v) for v in baseline}

    added = sorted(current_by_key[k] for k in current_by_key.keys() - baseline_keys)
    fixed = sorted(v for v in baseline if violation_key(v) not in current_by_key)

    if fixed:
        print(f"\ngood: {len(fixed)} baseline violation(s) no longer present.")
        print("Run tools/ci/check_layering.py --write-baseline to lock the improvement in.")

    if added:
        print(f"\nFAILED: {len(added)} NEW layering violation(s)")
        for v in added[:40]:
            print("  " + v)
        if len(added) > 40:
            print(f"  ... and {len(added) - 40} more")
        print("\nAn include may point down a layer or sideways, never up.")
        return 1

    print(f"OK: no new layering violations ({len(baseline)} inherited, being paid down)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
