#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
"""Voice TSV manifest validation, .def subtitle sync, and .dfls lipsync pipeline (AUD-09).

Handles both screenplay TSV manifest schemas:
  - New lines:       line_id, act, unit|scene_or_bridge, speaker, words, text
  - Retail rewrites: retail_key, def_file, ..., rewritten_text|polished_text

Validates .def key resolution and FMT-21 quote safety (UI-08 subtitles), audits
audio/lipsync coverage, updates .def files on --apply, and delegates .dfls
building to tools/lipsync/build_lipsync.py without writing into data/*/sound/.

Usage:
    python3 tools/lipsync/voice_pipeline.py validate --game jo --data-root data \\
        --new JO_Voice_Manifest.tsv --rewrite JO_Retail_Rewrite_Manifest.tsv
    python3 tools/lipsync/voice_pipeline.py sync-def --game jo --data-root data \\
        --new JO_Voice_Manifest.tsv --rewrite JO_Retail_Rewrite_Manifest.tsv --dry-run
    python3 tools/lipsync/voice_pipeline.py --selftest
"""

from __future__ import annotations

import argparse
import csv
import dataclasses
import json
import os
import re
import subprocess
import sys
import tempfile
from pathlib import Path

DEF_LINE_RE = re.compile(r'^([A-Za-z0-9_]+)\s+"(.*)"\s*$')
AUDIO_EXTS = (".ogg", ".mp3", ".wav")
LIP_EXTS = (".dfls", ".lip")


@dataclasses.dataclass
class VoiceEntry:
    kind: str       # "new" or "rewrite"
    key: str
    speaker: str
    text: str
    def_file: str   # target .def basename (e.g. "coruscant.def" or "remaster_lines.def")
    source_tsv: str
    row_num: int


def sanitize_def_text(raw: str) -> str:
    """Normalize smart punctuation and eliminate embedded double quotes (FMT-21)."""
    s = raw.strip()
    replacements = (
        ("\u2014", "--"),   # em-dash
        ("\u2013", "-"),    # en-dash
        ("\u2018", "'"),    # left single quote
        ("\u2019", "'"),    # right single quote
        ("\u201c", "'"),    # left double quote
        ("\u201d", "'"),    # right double quote
        ("\u2026", "..."),  # ellipsis
        ("\u00a0", " "),    # nbsp
        ('"', "'"),         # raw double quotes truncate .def values (FMT-21)
        ("\r", " "),
        ("\n", " "),
    )
    for src, dst in replacements:
        s = s.replace(src, dst)
    s = re.sub(r"\s{2,}", " ", s)
    return s.strip()


def load_tsv_manifest(path: Path, default_new_def: str = "remaster_lines.def") -> list[VoiceEntry]:
    entries: list[VoiceEntry] = []
    with path.open("r", encoding="utf-8-sig", newline="") as f:
        reader = csv.DictReader(f, delimiter="\t")
        if not reader.fieldnames:
            raise ValueError(f"{path}: empty TSV header")
        fields = {c.strip() for c in reader.fieldnames if c}
        is_rewrite = "retail_key" in fields
        is_new = "line_id" in fields
        if not (is_rewrite or is_new):
            raise ValueError(f"{path}: unrecognized TSV columns {sorted(fields)}")

        for row_idx, row in enumerate(reader, 2):
            norm = {(k.strip() if k else ""): (v.strip() if v else "") for k, v in row.items()}
            if is_rewrite:
                key = norm.get("retail_key", "")
                def_file = norm.get("def_file", "")
                text = norm.get("rewritten_text") or norm.get("polished_text") or norm.get("text", "")
                speaker = norm.get("speaker", "")
                kind = "rewrite"
            else:
                key = norm.get("line_id", "")
                def_file = norm.get("def_file") or default_new_def
                text = norm.get("text", "")
                speaker = norm.get("speaker", "")
                kind = "new"
            if not key and not text:
                continue
            entries.append(VoiceEntry(
                kind=kind,
                key=key,
                speaker=speaker,
                text=text,
                def_file=def_file,
                source_tsv=str(path),
                row_num=row_idx,
            ))
    return entries


def parse_def_file(path: Path) -> tuple[dict[str, str], list[str]]:
    """Parse a DF3 .def file into {key: text} and report any malformed lines."""
    keys: dict[str, str] = {}
    errors: list[str] = []
    if not path.is_file():
        return keys, errors
    for lineno, raw in enumerate(path.read_text(encoding="utf-8", errors="replace").splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith("#") or line.startswith("//"):
            continue
        m = DEF_LINE_RE.match(line)
        if not m:
            errors.append(f"{path}:{lineno}: malformed .def line")
            continue
        key, val = m.group(1), m.group(2)
        # Escaped quotes (\") are valid in DF3 .def (FMT-21); unescaped inner quotes are malformed.
        stripped_escapes = val.replace(r'\"', "")
        if '"' in stripped_escapes:
            errors.append(f"{path}:{lineno}: unescaped inner quote in {key}")
        keys[key] = val
    return keys, errors


def index_files_by_stem(root: Path, exts: tuple[str, ...]) -> dict[str, Path]:
    found: dict[str, Path] = {}
    if not root.is_dir():
        return found
    for base, _dirs, files in os.walk(root):
        for name in files:
            low = name.lower()
            for ext in exts:
                if low.endswith(ext):
                    stem = low[: -len(ext)]
                    found.setdefault(stem, Path(base) / name)
                    break
    return found


def validate_manifests(
    entries: list[VoiceEntry],
    data_root: Path,
    game: str,
    audio_dir: Path | None = None,
    lipsync_dir: Path | None = None,
) -> dict:
    text_dir = data_root / game / "text" / "en"
    snd_dir = audio_dir if audio_dir is not None else (data_root / game / "sound")
    lip_dir = lipsync_dir if lipsync_dir is not None else (data_root / game / "lipsync")

    # Cache parsed .def files; only report parse errors for .def files referenced by this manifest.
    referenced_defs = {e.def_file.lower() for e in entries if e.def_file}
    def_cache: dict[str, dict[str, str]] = {}
    def_parse_errors: list[str] = []
    if text_dir.is_dir():
        for df in sorted(text_dir.glob("*.def")):
            parsed, errs = parse_def_file(df)
            def_cache[df.name.lower()] = parsed
            if df.name.lower() in referenced_defs:
                def_parse_errors.extend(errs)

    audio_index = index_files_by_stem(snd_dir, AUDIO_EXTS)
    lip_index = index_files_by_stem(lip_dir, LIP_EXTS)

    seen_keys: dict[str, VoiceEntry] = {}
    errors: list[str] = list(def_parse_errors)
    warnings: list[str] = []
    rows_report: list[dict] = []

    rewrite_found = 0
    rewrite_total = 0
    new_total = 0
    audio_found = 0
    lip_found = 0

    for e in entries:
        if not e.key:
            errors.append(f"{e.source_tsv}:{e.row_num}: empty key")
            continue
        if not e.text:
            errors.append(f"{e.source_tsv}:{e.row_num}: empty text for {e.key}")
            continue

        k_low = e.key.lower()
        if k_low in seen_keys:
            prev = seen_keys[k_low]
            errors.append(
                f"{e.source_tsv}:{e.row_num}: duplicate key '{e.key}' "
                f"(already defined in {prev.source_tsv}:{prev.row_num})"
            )
            continue
        seen_keys[k_low] = e

        sanitized = sanitize_def_text(e.text)
        if '"' in sanitized:
            errors.append(f"{e.source_tsv}:{e.row_num}: quote remains after sanitization for {e.key}")

        def_hit = False
        def_name_low = e.def_file.lower()
        if e.kind == "rewrite":
            rewrite_total += 1
            if not e.def_file:
                errors.append(f"{e.source_tsv}:{e.row_num}: rewrite {e.key} missing def_file")
            else:
                table = def_cache.get(def_name_low)
                if table is not None and e.key in table:
                    def_hit = True
                    rewrite_found += 1
                else:
                    # Fallback check across all .def files (merged maps consolidate .def files)
                    alt = [name for name, tbl in def_cache.items() if e.key in tbl]
                    if alt:
                        def_hit = True
                        rewrite_found += 1
                        warnings.append(f"rewrite {e.key}: found in {alt[0]} instead of {e.def_file}")
                    elif table is None:
                        errors.append(f"rewrite {e.key}: target def file '{e.def_file}' not found and key missing under {text_dir}")
                    else:
                        errors.append(f"rewrite {e.key}: key missing from {e.def_file} and all .def files in {text_dir}")
        else:
            new_total += 1
            table = def_cache.get(def_name_low, {})
            def_hit = e.key in table

        has_audio = k_low in audio_index
        has_lip = k_low in lip_index
        if has_audio:
            audio_found += 1
        if has_lip:
            lip_found += 1

        rows_report.append({
            "kind": e.kind,
            "key": e.key,
            "speaker": e.speaker,
            "def_file": e.def_file,
            "def_present": def_hit,
            "audio_present": has_audio,
            "lipsync_present": has_lip,
            "sanitized_text": sanitized,
        })

    return {
        "game": game,
        "total_entries": len(entries),
        "new_lines": new_total,
        "rewrite_lines": rewrite_total,
        "rewrite_keys_resolved": rewrite_found,
        "audio_present": audio_found,
        "lipsync_present": lip_found,
        "errors": errors,
        "warnings": warnings,
        "rows": rows_report,
    }


def sync_def_files(
    entries: list[VoiceEntry],
    data_root: Path,
    game: str,
    apply: bool = False,
) -> tuple[int, int, list[str]]:
    """Patch rewrite keys in place and write/update new lines in target .def files."""
    text_dir = data_root / game / "text" / "en"
    by_file: dict[str, list[VoiceEntry]] = {}
    for e in entries:
        if e.key and e.text and e.def_file:
            by_file.setdefault(e.def_file, []).append(e)

    updated_keys = 0
    added_keys = 0
    touched_files: list[str] = []

    for def_name, group in sorted(by_file.items()):
        target = text_dir / def_name
        existing_lines = target.read_text(encoding="utf-8", errors="replace").splitlines() if target.is_file() else []
        want = {e.key: sanitize_def_text(e.text) for e in group}
        seen: set[str] = set()
        new_lines: list[str] = []
        changed = False

        for line in existing_lines:
            m = DEF_LINE_RE.match(line.strip())
            if m and m.group(1) in want:
                k = m.group(1)
                seen.add(k)
                replacement = f'{k} "{want[k]}"'
                if line != replacement:
                    changed = True
                    updated_keys += 1
                new_lines.append(replacement)
            else:
                new_lines.append(line)

        for e in group:
            if e.key not in seen:
                seen.add(e.key)
                if not existing_lines and not new_lines:
                    new_lines.append(f"# Generated/synced by tools/lipsync/voice_pipeline.py (AUD-09)")
                new_lines.append(f'{e.key} "{want[e.key]}"')
                added_keys += 1
                changed = True

        if changed:
            touched_files.append(str(target))
            if apply:
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text("\n".join(new_lines) + "\n", encoding="utf-8", newline="\n")

    return updated_keys, added_keys, touched_files


def selftest() -> int:
    failures: list[str] = []

    def check(cond: bool, msg: str) -> None:
        print(("ok   " if cond else "FAIL ") + msg)
        if not cond:
            failures.append(msg)

    # 1. Smart punctuation & quote sanitization (prevents FMT-21)
    s = sanitize_def_text('Hold on \u2014 "she\'s" coming\u2026')
    check('"' not in s and "--" in s and "..." in s, f"sanitize_def_text removes inner quotes ({s!r})")

    with tempfile.TemporaryDirectory() as tmp:
        td = Path(tmp)
        data_root = td / "data"
        en_dir = data_root / "jo" / "text" / "en"
        en_dir.mkdir(parents=True)
        (en_dir / "coruscant.def").write_text(
            '03MOM003 "Old line."\n03KYK001 "Keep me."\n', encoding="utf-8"
        )
        snd_dir = data_root / "jo" / "sound" / "chars" / "kyle"
        snd_dir.mkdir(parents=True)
        (snd_dir / "03mom003.ogg").write_bytes(b"OggS")
        lip_dir = data_root / "jo" / "lipsync"
        lip_dir.mkdir(parents=True)
        (lip_dir / "03mom003.dfls").write_bytes(b"DF3L")

        new_tsv = td / "JO_Voice_Manifest.tsv"
        new_tsv.write_text(
            "line_id\tact\tunit\tspeaker\twords\ttext\n"
            'JO_001\tACT I\tCORUSCANT\tJAN\t5\tYou still won\u2019t touch "it".\n',
            encoding="utf-8",
        )
        rw_tsv = td / "JO_Retail_Rewrite_Manifest.tsv"
        rw_tsv.write_text(
            "retail_key\tdef_file\tspeaker\tbranch\told_words\tnew_words\trewritten_text\n"
            "03MOM003\tcoruscant.def\tMON MOTHMA\tALL\t2\t4\tEverything we know \u2014 updated.\n",
            encoding="utf-8",
        )

        entries = load_tsv_manifest(new_tsv) + load_tsv_manifest(rw_tsv)
        rep = validate_manifests(entries, data_root, "jo")
        check(len(rep["errors"]) == 0, f"clean manifest validates with 0 errors ({rep['errors']})")
        check(rep["new_lines"] == 1 and rep["rewrite_lines"] == 1 and rep["rewrite_keys_resolved"] == 1,
              "counts new=1, rewrite=1, resolved=1")
        check(rep["audio_present"] == 1 and rep["lipsync_present"] == 1,
              "audio and .dfls presence indexed case-insensitively")

        # Sync dry-run does not modify disk
        upd, add, files = sync_def_files(entries, data_root, "jo", apply=False)
        check(upd == 1 and add == 1 and len(files) == 2, f"dry-run plans 1 update + 1 add across 2 files ({upd},{add})")
        check("Old line." in (en_dir / "coruscant.def").read_text(encoding="utf-8"), "dry-run leaves disk untouched")

        # Sync apply updates coruscant.def and creates remaster_lines.def with clean quoting
        sync_def_files(entries, data_root, "jo", apply=True)
        parsed_cor, errs_cor = parse_def_file(en_dir / "coruscant.def")
        parsed_new, errs_new = parse_def_file(en_dir / "remaster_lines.def")
        check(not errs_cor and not errs_new, "synced .def files parse with 0 FMT-21 errors")
        check(parsed_cor.get("03MOM003") == "Everything we know -- updated." and parsed_cor.get("03KYK001") == "Keep me.",
              "rewrite patched in-place while preserving untouched keys")
        check(parsed_new.get("JO_001") == "You still won't touch 'it'.",
              f"new line written with sanitized quotes ({parsed_new.get('JO_001')!r})")

        # Duplicate & missing rewrite key refused
        bad_tsv = td / "bad.tsv"
        bad_tsv.write_text(
            "retail_key\tdef_file\tspeaker\tpolished_text\n"
            "NO_SUCH_KEY\tcoruscant.def\tKYLE\tMissing.\n"
            "03MOM003\tcoruscant.def\tMON\tDup.\n",
            encoding="utf-8",
        )
        bad_rep = validate_manifests(entries + load_tsv_manifest(bad_tsv), data_root, "jo")
        check(len(bad_rep["errors"]) >= 2, f"duplicate and missing rewrite keys caught ({bad_rep['errors']})")

    if failures:
        print(f"voice_pipeline: {len(failures)} selftest failure(s)", file=sys.stderr)
        return 1
    print("voice_pipeline: selftest passed")
    return 0


def main(argv: list[str]) -> int:
    p = argparse.ArgumentParser(description="Validate & import screenplay voice TSV manifests (AUD-09).")
    p.add_argument("--selftest", action="store_true", help="run built-in self-tests")
    sub = p.add_subparsers(dest="cmd")

    for name in ("validate", "sync-def"):
        sp = sub.add_parser(name)
        sp.add_argument("--game", choices=("jo", "ja"), required=True)
        sp.add_argument("--data-root", default="data")
        sp.add_argument("--new", dest="new_tsvs", action="append", default=[], help="new voice lines TSV manifest")
        sp.add_argument("--rewrite", dest="rewrite_tsvs", action="append", default=[], help="retail rewrite TSV manifest")
        sp.add_argument("--new-def", default="remaster_lines.def", help="target .def for new lines")
        if name == "validate":
            sp.add_argument("--audio-dir", help="override audio directory for coverage audit")
            sp.add_argument("--lipsync-dir", help="override lipsync directory for .dfls audit")
            sp.add_argument("--json", dest="json_out", help="write full report JSON")
            sp.add_argument("--strict", action="store_true", help="exit 1 if any validation errors")
        else:
            sp.add_argument("--apply", action="store_true", help="write changes to .def files (default is dry-run)")

    sp_lip = sub.add_parser("build-lipsync", help="delegate batch .dfls generation to tools/lipsync/build_lipsync.py")
    sp_lip.add_argument("--from-dir", help="directory of Rhubarb TSV/JSON files")
    sp_lip.add_argument("--sound-dir", help="directory of voice audio files for external rhubarb CLI")
    sp_lip.add_argument("--out-dir", required=True, help="target lipsync/ output directory (never sound/)")
    sp_lip.add_argument("--rhubarb", default="rhubarb", help="rhubarb binary path")

    args = p.parse_args(argv[1:])
    if args.selftest:
        return selftest()
    if not args.cmd:
        p.error("choose a subcommand (validate, sync-def, build-lipsync) or --selftest")

    if args.cmd == "build-lipsync":
        script = Path(__file__).resolve().parent / "build_lipsync.py"
        cmd = [sys.executable, str(script), "--out-dir", args.out_dir]
        if args.from_dir:
            cmd += ["--from-dir", args.from_dir]
        if args.sound_dir:
            cmd += ["--sound-dir", args.sound_dir, "--rhubarb", args.rhubarb]
        return subprocess.call(cmd)

    entries: list[VoiceEntry] = []
    for t in args.new_tsvs:
        entries.extend(load_tsv_manifest(Path(t), default_new_def=args.new_def))
    for t in args.rewrite_tsvs:
        entries.extend(load_tsv_manifest(Path(t), default_new_def=args.new_def))

    if args.cmd == "validate":
        rep = validate_manifests(
            entries,
            Path(args.data_root),
            args.game,
            audio_dir=Path(args.audio_dir) if args.audio_dir else None,
            lipsync_dir=Path(args.lipsync_dir) if args.lipsync_dir else None,
        )
        print(
            f"voice_pipeline ({args.game}): {rep['total_entries']} entries "
            f"(new={rep['new_lines']}, rewrite={rep['rewrite_lines']}, "
            f"rewrite_def_resolved={rep['rewrite_keys_resolved']}/{rep['rewrite_lines']}, "
            f"audio={rep['audio_present']}/{rep['total_entries']}, "
            f"lipsync={rep['lipsync_present']}/{rep['total_entries']}, "
            f"errors={len(rep['errors'])}, warnings={len(rep['warnings'])})"
        )
        for w in rep["warnings"][:15]:
            print(f"  WARN: {w}")
        if len(rep["warnings"]) > 15:
            print(f"  ... and {len(rep['warnings']) - 15} more warning(s)")
        for e in rep["errors"][:25]:
            print(f"  ERR:  {e}")
        if len(rep["errors"]) > 25:
            print(f"  ... and {len(rep['errors']) - 25} more error(s)")
        if args.json_out:
            out = Path(args.json_out)
            out.parent.mkdir(parents=True, exist_ok=True)
            out.write_text(json.dumps(rep, indent=2) + "\n", encoding="utf-8")
        return 1 if (args.strict and rep["errors"]) else 0

    if args.cmd == "sync-def":
        upd, add, files = sync_def_files(entries, Path(args.data_root), args.game, apply=args.apply)
        mode = "APPLIED" if args.apply else "DRY-RUN"
        print(f"voice_pipeline sync-def ({mode}, {args.game}): {upd} updated, {add} added across {len(files)} .def file(s)")
        for f in files:
            print(f"  {f}")
        return 0

    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
