#!/usr/bin/env python3
"""Validate Hazard Engine .dfscript manifests and optional EF1/EF2 data scripts.

Always validates tracked game descriptors under games/{ef1,ef2,shared}/**/*.dfscript:
  1. Non-empty file with `@version 1` and `@kind <data|script>` header directives.
  2. Balanced `{}` braces, no `//` comments, and no unterminated strings.
  3. Required schema blocks/keys in games/{ef1,ef2}/{game,campaign,hub_schedule}.dfscript.

When `--data <dir>` is passed (or `<root>/data/{ef1,ef2}` exists), also validates
all migrated `.dfscript` files under `<data>/{ef1,ef2,shared}/` for header
directives, brace balance, and absence of leading `//` comments.

Usage:
    tools/ci/check_dfscripts.py [root] [--data <dir>]
"""

from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

VALID_KINDS = frozenset({"data", "script"})
RE_VERSION = re.compile(r"^@version\s+(\d+)\s*$", re.MULTILINE)
RE_KIND = re.compile(r"^@kind\s+([A-Za-z0-9_]+)\s*$", re.MULTILINE)


def validate_dfscript_file(path: Path, rel: str, strict_repo: bool) -> list[str]:
    errs: list[str] = []
    text = path.read_text(encoding="utf-8", errors="replace")
    if not text.strip():
        return [f"{rel}: empty .dfscript file"]

    mv = RE_VERSION.search(text)
    if not mv:
        errs.append(f"{rel}: missing '@version 1' directive")
    elif mv.group(1) != "1":
        errs.append(f"{rel}: unsupported @version {mv.group(1)} (expected 1)")

    mk = RE_KIND.search(text)
    kind = ""
    if not mk:
        errs.append(f"{rel}: missing '@kind <data|script>' directive")
    else:
        kind = mk.group(1)
        if kind not in VALID_KINDS:
            errs.append(f"{rel}: invalid @kind '{kind}' (expected data or script)")

    depth = 0
    for lineno, line in enumerate(text.splitlines(), 1):
        stripped = line.lstrip()
        if stripped.startswith("//"):
            errs.append(f"{rel}:{lineno}: uses '//' comment (dfscript comments must use '#')")
            continue

        in_str = False
        esc = False
        i = 0
        n = len(line)
        while i < n:
            ch = line[i]
            if in_str:
                if esc:
                    esc = False
                elif ch == "\\":
                    esc = True
                elif ch == '"':
                    in_str = False
                i += 1
                continue
            if ch == "#":
                break
            if ch == '"':
                in_str = True
            elif strict_repo and ch == "/" and i + 1 < n and line[i + 1] == "/":
                errs.append(f"{rel}:{lineno}: uses '//' comment (dfscript comments must use '#')")
                break
            elif ch == "{":
                depth += 1
            elif ch == "}":
                depth -= 1
                if depth < 0:
                    errs.append(f"{rel}:{lineno}: unexpected '}}'")
                    depth = 0
            i += 1
        if strict_repo and in_str:
            errs.append(f"{rel}:{lineno}: unterminated string literal")

    if depth != 0:
        errs.append(f"{rel}: unbalanced braces (net depth {depth})")
    return errs


def validate_repo_schemas(games_dir: Path) -> list[str]:
    errs: list[str] = []
    for game in ("ef1", "ef2"):
        gdir = games_dir / game

        game_desc = gdir / "game.dfscript"
        if not game_desc.is_file():
            errs.append(f"games/{game}/game.dfscript: missing")
        else:
            txt = game_desc.read_text(encoding="utf-8", errors="replace")
            for needle in ("game {", "id:", f"dir: {game}", "title:",
                           "default_map:", "opening_movies:", "movies {"):
                if needle not in txt:
                    errs.append(f"games/{game}/game.dfscript: missing '{needle}'")

        campaign = gdir / "campaign.dfscript"
        if not campaign.is_file():
            errs.append(f"games/{game}/campaign.dfscript: missing")
        else:
            txt = campaign.read_text(encoding="utf-8", errors="replace")
            for needle in ("campaign {", "season_number:", "hub_map:", "episodes {"):
                if needle not in txt:
                    errs.append(f"games/{game}/campaign.dfscript: missing '{needle}'")

        schedule = gdir / "hub_schedule.dfscript"
        if not schedule.is_file():
            errs.append(f"games/{game}/hub_schedule.dfscript: missing")
        else:
            txt = schedule.read_text(encoding="utf-8", errors="replace")
            entries = [l for l in txt.splitlines() if l.lstrip().startswith("entry ")]
            if not entries:
                errs.append(f"games/{game}/hub_schedule.dfscript: no 'entry' lines found")

    return errs


def scan_tree(base: Path, subdirs: tuple[str, ...], strict_repo: bool) -> tuple[int, list[str]]:
    count = 0
    errs: list[str] = []
    for sub in subdirs:
        sdir = base / sub
        if not sdir.is_dir():
            continue
        for p in sorted(sdir.rglob("*.dfscript")):
            if not p.is_file():
                continue
            rel = p.relative_to(base).as_posix()
            errs.extend(validate_dfscript_file(p, rel, strict_repo=strict_repo))
            count += 1
    return count, errs


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Validate Hazard Engine .dfscript files.")
    ap.add_argument("root", nargs="?", default=None,
                    help="Repository root (defaults to parent of tools/ci)")
    ap.add_argument("--data", default=None,
                    help="Optional runtime data root containing ef1/ and ef2/ .dfscript trees")
    args = ap.parse_args(argv)

    root = Path(args.root).resolve() if args.root else Path(__file__).resolve().parents[2]
    games_dir = root / "games"
    if not games_dir.is_dir():
        print(f"check_dfscripts: ERROR: missing games/ directory under {root}", file=sys.stderr)
        return 1

    repo_count, all_errors = scan_tree(games_dir, ("ef1", "ef2", "shared"), strict_repo=True)
    if repo_count == 0:
        print(f"check_dfscripts: ERROR: found 0 .dfscript files under {games_dir}", file=sys.stderr)
        return 1
    all_errors.extend(validate_repo_schemas(games_dir))

    data_count = 0
    data_dir: Path | None = None
    if args.data:
        data_dir = Path(args.data).resolve()
        if not data_dir.is_dir():
            print(f"check_dfscripts: ERROR: --data directory not found: {data_dir}", file=sys.stderr)
            return 1
    else:
        default_data = root / "data"
        if (default_data / "ef1").is_dir() or (default_data / "ef2").is_dir():
            data_dir = default_data

    if data_dir is not None:
        data_count, data_errs = scan_tree(data_dir, ("ef1", "ef2", "shared"), strict_repo=False)
        if args.data and data_count == 0:
            all_errors.append(f"{data_dir}: found 0 .dfscript files under ef1/ef2/shared")
        all_errors.extend(data_errs)

    if all_errors:
        for e in all_errors[:40]:
            print(f"  FAIL: {e}", file=sys.stderr)
        if len(all_errors) > 40:
            print(f"  ... and {len(all_errors) - 40} more", file=sys.stderr)
        return 1

    if data_dir is not None:
        print(f"check_dfscripts: OK ({repo_count} repo games/ + {data_count} data/ .dfscript files)")
    else:
        print(f"check_dfscripts: OK ({repo_count} repo games/ .dfscript files)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
