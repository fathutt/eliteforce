#!/usr/bin/env python3
"""AI-04: Validate gameplay .dfscript graph reachability, refs, and SET_* keys.

Scans data/{jo,ja}/level/*.dfw (ENTS chunk, DFW v2) and data/{jo,ja,shared}/script/
to verify:
  1. Every .dfscript under data/{jo,ja}/script/ is reachable from a .dfw entity
     or transitively via run(...) / SET_*SCRIPT / SET_CINEMATIC_SKIPSCRIPT.
  2. Every run(...) and SET_*SCRIPT target in reachable scripts resolves to an
     existing .dfscript (in the game dir or data/shared/script/).
  3. Every set("SET_...", ...) key in reachable scripts exists in setTable[].

If data/ is not present (e.g. a source-only checkout), prints a notice and exits 0.
Pass --prune to remove unreachable .dfscript files and empty directories.
"""

from __future__ import annotations

import os
import re
import struct
import sys
from collections import deque
from pathlib import Path

ENTITY_SCRIPT_KEYS = frozenset({
    "spawnscript",
    "usescript",
    "awakescript",
    "angerscript",
    "attackscript",
    "victoryscript",
    "lostenemyscript",
    "painscript",
    "fleescript",
    "deathscript",
    "delayscript",
    "blockedscript",
    "ffirescript",
    "ffdeathscript",
    "mindtrickscript",
})

SET_SCRIPT_KEYS = frozenset({
    "SET_SPAWNSCRIPT",
    "SET_USESCRIPT",
    "SET_AWAKESCRIPT",
    "SET_ANGERSCRIPT",
    "SET_ATTACKSCRIPT",
    "SET_VICTORYSCRIPT",
    "SET_LOSTENEMYSCRIPT",
    "SET_PAINSCRIPT",
    "SET_FLEESCRIPT",
    "SET_DEATHSCRIPT",
    "SET_DELAYEDSCRIPT",
    "SET_BLOCKEDSCRIPT",
    "SET_FFIRESCRIPT",
    "SET_FFDEATHSCRIPT",
    "SET_MINDTRICKSCRIPT",
    "SET_CINEMATIC_SKIPSCRIPT",
})

RE_BS_STATE = re.compile(r"^BS_[A-Z0-9_]+$")
RE_RUN = re.compile(r'\brun\s*\(\s*"([^"]+)"\s*\)')
RE_SET_STR = re.compile(r'\bset\s*\(\s*"(SET_[A-Z0-9_]+)"\s*,\s*"([^"]*)"')
RE_SET_ANY = re.compile(r'\bset\s*\(\s*"(SET_[A-Z0-9_]+)"')
RE_ENUM2STR = re.compile(r'ENUM2STRING\s*\(\s*(SET_[A-Z0-9_]+)\s*\)')


def normalize_script_name(raw: str) -> str:
    s = raw.strip().replace("\\", "/")
    while s.startswith("/"):
        s = s[1:]
    low = s.lower()
    if not low or low in ("null", "default"):
        return ""
    for prefix in ("scripts/", "script/"):
        if low.startswith(prefix):
            low = low[len(prefix):]
            break
    for ext in (".dfscript", ".ibi"):
        if low.endswith(ext):
            low = low[:-len(ext)]
            break
    return low.strip("/")


def read_dfw_str(buf: memoryview, off: int) -> tuple[str, int]:
    (slen,) = struct.unpack_from("<H", buf, off)
    off += 2
    text = bytes(buf[off:off + slen]).decode("latin-1")
    off += slen
    off = (off + 3) & ~3
    return text, off


def extract_dfw_script_refs(dfw_path: Path) -> set[str]:
    data = dfw_path.read_bytes()
    mv = memoryview(data)
    if len(data) < 16 or data[:4] != b"DFW\x00":
        return set()
    major, _minor, chunk_count = struct.unpack_from("<HHI", mv, 4)
    if major != 2:
        return set()
    ents_off = ents_size = 0
    off = 16
    for _ in range(chunk_count):
        fourcc = bytes(mv[off:off + 4])
        c_off, c_size = struct.unpack_from("<II", mv, off + 4)
        off += 12
        if fourcc == b"ENTS":
            ents_off, ents_size = c_off, c_size
            break
    if not ents_size:
        return set()

    refs: set[str] = set()
    pos = ents_off
    (ent_count,) = struct.unpack_from("<I", mv, pos)
    pos += 4
    for _ in range(ent_count):
        _classname, pos = read_dfw_str(mv, pos)
        _submodel, prop_count = struct.unpack_from("<iI", mv, pos)
        pos += 8
        for _ in range(prop_count):
            key, pos = read_dfw_str(mv, pos)
            ptype = mv[pos]
            pos += 4  # u8 type + 3 pad
            if ptype == 0:
                val, pos = read_dfw_str(mv, pos)
                if key.lower() in ENTITY_SCRIPT_KEYS:
                    raw = val.strip()
                    if raw and not RE_BS_STATE.match(raw):
                        norm = normalize_script_name(raw)
                        if norm:
                            refs.add(norm)
            elif ptype in (1, 2, 5):
                pos += 4
            elif ptype == 3:
                pos += 12
            elif ptype == 4:
                pos += 16
            else:
                raise ValueError(f"{dfw_path}: unknown ENTS prop type {ptype}")
    return refs


def load_valid_set_keys(root: Path) -> set[str]:
    sim_dir = root / "src" / "game" / "common" / "sim"
    for name in ("df3_script_entity.cpp", "Q3_Interface.cpp"):
        p = sim_dir / name
        if p.is_file():
            text = p.read_text(encoding="utf-8", errors="replace")
            keys = set(RE_ENUM2STR.findall(text))
            if keys:
                return keys
    return set()


def parse_script_file(path: Path) -> tuple[set[str], set[str]]:
    """Return (referenced_scripts, used_set_keys) ignoring # comments."""
    refs: set[str] = set()
    set_keys: set[str] = set()
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        code = line.split("#", 1)[0]
        if not code.strip():
            continue
        for m in RE_RUN.finditer(code):
            norm = normalize_script_name(m.group(1))
            if norm:
                refs.add(norm)
        for m in RE_SET_STR.finditer(code):
            key, val = m.group(1), m.group(2)
            if key in SET_SCRIPT_KEYS:
                raw = val.strip()
                if raw and not RE_BS_STATE.match(raw):
                    norm = normalize_script_name(raw)
                    if norm:
                        refs.add(norm)
        for m in RE_SET_ANY.finditer(code):
            set_keys.add(m.group(1))
    return refs, set_keys


def collect_scripts(script_dir: Path) -> dict[str, Path]:
    out: dict[str, Path] = {}
    if not script_dir.is_dir():
        return out
    for p in script_dir.rglob("*.dfscript"):
        rel = p.relative_to(script_dir).as_posix()
        norm = normalize_script_name(rel)
        if norm:
            out[norm] = p
    return out


def check_game(
    data_dir: Path,
    game: str,
    shared_scripts: dict[str, Path],
    valid_set_keys: set[str],
    prune: bool,
) -> tuple[int, list[str]]:
    level_dir = data_dir / game / "level"
    script_dir = data_dir / game / "script"
    if not level_dir.is_dir() or not script_dir.is_dir():
        return 0, []

    all_scripts = collect_scripts(script_dir)
    roots: set[str] = set()
    for dfw in sorted(level_dir.glob("*.dfw")):
        roots |= extract_dfw_script_refs(dfw)

    visited: set[str] = set()
    broken_script_refs: list[str] = []
    unknown_set_keys: list[str] = []
    q: deque[str] = deque()

    for r in sorted(roots):
        if r in all_scripts or r in shared_scripts:
            if r not in visited:
                visited.add(r)
                q.append(r)

    while q:
        cur = q.popleft()
        path = all_scripts.get(cur) or shared_scripts.get(cur)
        if path is None:
            continue
        refs, keys = parse_script_file(path)
        for k in sorted(keys):
            if valid_set_keys and k not in valid_set_keys:
                unknown_set_keys.append(f"{game}/{cur}: unknown set key {k}")
        for target in sorted(refs):
            if target in all_scripts or target in shared_scripts:
                if target not in visited:
                    visited.add(target)
                    q.append(target)
            else:
                broken_script_refs.append(f"{game}/{cur} -> missing script {target}")

    unreachable = sorted(k for k in all_scripts if k not in visited)
    pruned = 0
    if prune and unreachable:
        for k in unreachable:
            all_scripts[k].unlink()
            pruned += 1
        # Clean empty directories under script_dir (bottom-up).
        for dirpath, _dirnames, _filenames in os.walk(script_dir, topdown=False):
            dp = Path(dirpath)
            if dp != script_dir:
                try:
                    dp.rmdir()
                except OSError:
                    pass
        unreachable = []

    errors: list[str] = []
    errors.extend(broken_script_refs)
    errors.extend(unknown_set_keys)
    for k in unreachable:
        errors.append(f"{game}: unreachable script {k}.dfscript")

    msg = f"check_dfscripts [{game}]: {len(all_scripts) - pruned} scripts ({len(visited)} reachable"
    if pruned:
        msg += f", pruned {pruned}"
    msg += f", {len(unreachable)} unreachable, {len(broken_script_refs)} broken refs, {len(unknown_set_keys)} unknown SET_*)"
    print(msg)
    return len(all_scripts) - pruned, errors


def main(argv: list[str]) -> int:
    prune = False
    args = []
    for a in argv:
        if a == "--prune":
            prune = True
        else:
            args.append(a)

    root = Path(args[0]).resolve() if args else Path(__file__).resolve().parents[2]
    data_dir = root / "data"
    if not (data_dir / "jo" / "level").is_dir() and not (data_dir / "ja" / "level").is_dir():
        print("check_dfscripts: data/ levels not present, skipping")
        return 0

    valid_set_keys = load_valid_set_keys(root)
    if not valid_set_keys:
        print("check_dfscripts: ERROR: could not load setTable keys", file=sys.stderr)
        return 1

    shared_scripts = collect_scripts(data_dir / "shared" / "script")
    all_errors: list[str] = []
    for game in ("jo", "ja"):
        _, errs = check_game(data_dir, game, shared_scripts, valid_set_keys, prune)
        all_errors.extend(errs)

    if all_errors:
        for e in all_errors[:40]:
            print(f"  FAIL: {e}", file=sys.stderr)
        if len(all_errors) > 40:
            print(f"  ... and {len(all_errors) - 40} more", file=sys.stderr)
        return 1

    print("check_dfscripts: OK")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
