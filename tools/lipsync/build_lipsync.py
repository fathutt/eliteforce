#!/usr/bin/env python3
"""Offline Rhubarb Lip Sync -> DF3 .dfls converter (MDL-09 / P5-3).

Converts Rhubarb Lip Sync TSV or JSON outputs (or invokes external `rhubarb`
CLI when --sound-dir is given) into compact binary `.dfls` viseme tracks.
Supports `.wav`, `.ogg` (native Rhubarb), and `.mp3` (decoded via `ffmpeg`
to a temporary 16 kHz mono WAV), with multi-threaded `--jobs N` execution.

IMPORTANT: Never writes into `data/*/sound/` or `data/*/music/`. Outputs go
strictly into the target `lipsync/` directory (e.g. `data/ja/lipsync/`).

Usage:
    # Single TSV/JSON file -> .dfls
    python3 tools/lipsync/build_lipsync.py --input line.json --output line.dfls

    # Batch directory of Rhubarb TSV/JSON files -> lipsync/*.dfls
    python3 tools/lipsync/build_lipsync.py --from-dir /tmp/rhubarb_out --out-dir data/ja/lipsync

    # Run external rhubarb CLI over audio tree (.wav/.ogg/.mp3) -> lipsync/*.dfls
    python3 tools/lipsync/build_lipsync.py --sound-dir data/ja/sound/chars --out-dir data/ja/lipsync --jobs 8
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import math
import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

DFLS_MAGIC = b"DF3L"
DFLS_VERSION = 1
MAX_CUES = 65536
VISEME_MAP = {"X": 0, "A": 1, "B": 2, "C": 3, "D": 4, "E": 5, "F": 6, "G": 7, "H": 8}
AUDIO_EXTS = {".wav", ".ogg", ".mp3"}


def parse_tsv(text: str) -> tuple[int, list[tuple[int, int]]]:
    cues: list[tuple[int, int]] = []
    max_ms = 0
    for raw in text.splitlines():
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split()
        if len(parts) < 2:
            raise ValueError(f"malformed TSV line: {raw!r}")
        sec = float(parts[0])
        if not math.isfinite(sec) or sec < 0.0:
            raise ValueError(f"invalid timestamp: {parts[0]!r}")
        vis_ch = parts[1][0].upper()
        if vis_ch not in VISEME_MAP:
            raise ValueError(f"unknown viseme: {parts[1]!r}")
        t_ms = int(round(sec * 1000.0))
        if cues and t_ms < cues[-1][0]:
            raise ValueError("TSV timestamps must be non-decreasing")
        cues.append((t_ms, VISEME_MAP[vis_ch]))
        max_ms = max(max_ms, t_ms)
    if not cues:
        raise ValueError("empty TSV input")
    return max_ms, cues


def parse_json(text: str) -> tuple[int, list[tuple[int, int]]]:
    doc = json.loads(text)
    raw_cues = doc.get("mouthCues")
    if not isinstance(raw_cues, list) or not raw_cues:
        raise ValueError("JSON missing non-empty mouthCues array")
    cues: list[tuple[int, int]] = []
    max_end_ms = 0
    for entry in raw_cues:
        start = float(entry["start"])
        end = float(entry.get("end", start))
        val = str(entry["value"]).strip().upper()
        if not val or val[0] not in VISEME_MAP:
            raise ValueError(f"unknown viseme: {val!r}")
        if not math.isfinite(start) or start < 0.0:
            raise ValueError(f"invalid start time: {start!r}")
        t_ms = int(round(start * 1000.0))
        if cues and t_ms < cues[-1][0]:
            raise ValueError("JSON mouthCues must be sorted by start time")
        cues.append((t_ms, VISEME_MAP[val[0]]))
        max_end_ms = max(max_end_ms, int(round(max(start, end) * 1000.0)))
    meta = doc.get("metadata") or {}
    dur_ms = int(round(float(meta.get("duration", 0.0)) * 1000.0))
    return max(dur_ms, max_end_ms), cues


def encode_dfls(duration_ms: int, cues: list[tuple[int, int]]) -> bytes:
    if len(cues) > MAX_CUES:
        raise ValueError(f"cue count {len(cues)} exceeds {MAX_CUES}")
    buf = bytearray()
    buf.extend(DFLS_MAGIC)
    buf.extend(struct.pack("<III", DFLS_VERSION, duration_ms, len(cues)))
    for t_ms, vis_id in cues:
        buf.extend(struct.pack("<IB3x", t_ms, vis_id))
    return bytes(buf)


def convert_file(src: Path, dst: Path) -> int:
    text = src.read_text(encoding="utf-8")
    if src.suffix.lower() == ".json" or text.lstrip().startswith("{"):
        dur_ms, cues = parse_json(text)
    else:
        dur_ms, cues = parse_tsv(text)
    payload = encode_dfls(dur_ms, cues)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(payload)
    return len(cues)


def discover_audio_files(sound_dir: Path) -> list[Path]:
    """Return deterministically sorted unique audio files (.wav > .ogg > .mp3 on stem collision)."""
    priority = {".wav": 0, ".ogg": 1, ".mp3": 2}
    chosen: dict[Path, Path] = {}
    for p in sorted(sound_dir.rglob("*")):
        if not p.is_file():
            continue
        ext = p.suffix.lower()
        if ext not in AUDIO_EXTS:
            continue
        stem_rel = p.relative_to(sound_dir).with_suffix("")
        prev = chosen.get(stem_rel)
        if prev is None or priority[ext] < priority[prev.suffix.lower()]:
            chosen[stem_rel] = p
    return [chosen[k] for k in sorted(chosen.keys())]


def _process_single_audio(
    audio_path: Path,
    sound_dir: Path,
    out_dir: Path,
    rhubarb_exe: str,
    ffmpeg_exe: str | None,
    skip_existing: bool,
) -> tuple[str, str]:
    rel = audio_path.relative_to(sound_dir)
    dst = out_dir / rel.with_suffix(".dfls")
    if skip_existing and dst.is_file() and dst.stat().st_size >= 16:
        return ("skipped", str(rel))

    ext = audio_path.suffix.lower()
    if ext == ".mp3":
        if not ffmpeg_exe:
            return ("failed", f"{audio_path}: ffmpeg required for .mp3 decoding")
        with tempfile.TemporaryDirectory(prefix="df3_lipsync_") as tmpdir:
            tmp_wav = Path(tmpdir) / "decoded.wav"
            dec = subprocess.run(
                [ffmpeg_exe, "-y", "-v", "error", "-i", str(audio_path), "-ar", "16000", "-ac", "1", str(tmp_wav)],
                capture_output=True,
                text=True,
                check=False,
            )
            if dec.returncode != 0 or not tmp_wav.is_file():
                return ("failed", f"{audio_path}: ffmpeg failed: {dec.stderr.strip()}")
            proc = subprocess.run(
                [rhubarb_exe, "-f", "json", str(tmp_wav)],
                capture_output=True,
                text=True,
                check=False,
            )
    else:
        proc = subprocess.run(
            [rhubarb_exe, "-f", "json", str(audio_path)],
            capture_output=True,
            text=True,
            check=False,
        )

    if proc.returncode != 0:
        return ("failed", f"{audio_path}: rhubarb failed: {proc.stderr.strip()}")

    try:
        dur_ms, cues = parse_json(proc.stdout)
        payload = encode_dfls(dur_ms, cues)
    except Exception as exc:
        return ("failed", f"{audio_path}: parse/encode error: {exc}")

    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_bytes(payload)
    return ("converted", str(rel))


def run_rhubarb_dir(
    sound_dir: Path,
    out_dir: Path,
    rhubarb_bin: str,
    ffmpeg_bin: str = "ffmpeg",
    jobs: int = 1,
    skip_existing: bool = False,
) -> int:
    exe = shutil.which(rhubarb_bin) or (rhubarb_bin if Path(rhubarb_bin).is_file() else None)
    if not exe:
        print(f"error: rhubarb binary not found: {rhubarb_bin}", file=sys.stderr)
        return 2
    ff_exe = shutil.which(ffmpeg_bin) or (ffmpeg_bin if Path(ffmpeg_bin).is_file() else None)

    files = discover_audio_files(sound_dir)
    if any(p.suffix.lower() == ".mp3" for p in files) and not ff_exe:
        print(f"error: .mp3 files found under {sound_dir} but ffmpeg binary not found: {ffmpeg_bin}", file=sys.stderr)
        return 2

    workers = max(1, int(jobs))
    converted = 0
    skipped = 0
    failed = 0

    if workers == 1:
        for p in files:
            status, detail = _process_single_audio(p, sound_dir, out_dir, exe, ff_exe, skip_existing)
            if status == "converted":
                converted += 1
            elif status == "skipped":
                skipped += 1
            else:
                failed += 1
                print(f"warn: {detail}", file=sys.stderr)
    else:
        with ThreadPoolExecutor(max_workers=workers) as pool:
            futs = [
                pool.submit(_process_single_audio, p, sound_dir, out_dir, exe, ff_exe, skip_existing)
                for p in files
            ]
            for fut in as_completed(futs):
                status, detail = fut.result()
                if status == "converted":
                    converted += 1
                elif status == "skipped":
                    skipped += 1
                else:
                    failed += 1
                    print(f"warn: {detail}", file=sys.stderr)

    print(
        f"converted {converted} audio file(s) (skipped {skipped}, failed {failed}, jobs={workers}) -> {out_dir}"
    )
    return 0 if failed == 0 else 1


def main() -> int:
    ap = argparse.ArgumentParser(description="Build DF3 .dfls lip-sync files from Rhubarb TSV/JSON or audio")
    ap.add_argument("--input", type=Path, help="Single Rhubarb .tsv or .json file")
    ap.add_argument("--output", type=Path, help="Output .dfls file (with --input)")
    ap.add_argument("--from-dir", type=Path, help="Directory of Rhubarb .tsv/.json files")
    ap.add_argument("--sound-dir", type=Path, help="Directory of .wav/.ogg/.mp3 files to process via rhubarb CLI")
    ap.add_argument("--out-dir", type=Path, help="Destination lipsync/ directory")
    ap.add_argument("--rhubarb", default="rhubarb", help="Path to rhubarb CLI executable")
    ap.add_argument("--ffmpeg", default="ffmpeg", help="Path to ffmpeg CLI executable (for .mp3 decoding)")
    ap.add_argument("--jobs", type=int, default=max(1, min(8, os.cpu_count() or 1)),
                    help="Parallel worker count for --sound-dir (default: min(8, cpu_count))")
    ap.add_argument("--skip-existing", action="store_true",
                    help="Skip audio files whose target .dfls already exists")
    args = ap.parse_args()

    if args.input:
        if not args.output:
            print("error: --output is required with --input", file=sys.stderr)
            return 2
        n = convert_file(args.input, args.output)
        print(f"wrote {args.output} ({n} cues)")
        return 0

    if args.from_dir:
        if not args.out_dir:
            print("error: --out-dir is required with --from-dir", file=sys.stderr)
            return 2
        count = 0
        for src in sorted(args.from_dir.rglob("*")):
            if src.suffix.lower() not in {".tsv", ".json", ".txt"} or not src.is_file():
                continue
            rel = src.relative_to(args.from_dir)
            dst = args.out_dir / rel.with_suffix(".dfls")
            convert_file(src, dst)
            count += 1
        print(f"converted {count} file(s) -> {args.out_dir}")
        return 0

    if args.sound_dir:
        if not args.out_dir:
            print("error: --out-dir is required with --sound-dir", file=sys.stderr)
            return 2
        return run_rhubarb_dir(
            args.sound_dir,
            args.out_dir,
            args.rhubarb,
            ffmpeg_bin=args.ffmpeg,
            jobs=args.jobs,
            skip_existing=args.skip_existing,
        )

    ap.print_help()
    return 2


if __name__ == "__main__":
    sys.exit(main())
