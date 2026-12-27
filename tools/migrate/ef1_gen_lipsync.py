#!/usr/bin/env python3
"""FACE-01: Acoustic formant/ZCR lip-sync generator (.dfls DF3L v1) for EF1 voices.

Decodes EF1 voice audio (data/ef1/sound/voice/** and sound/vox_d/**) to 16 kHz
mono PCM via ffmpeg and classifies 20 ms speech frames into the 9 Preston Blair /
Rhubarb visemes (X, A..H) matching src/asset/dfls.h binary layout ("DF3L" v1).
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import os
from pathlib import Path
import struct
import subprocess
import sys
import time
import numpy as np

DFLS_MAGIC = b"DF3L"
DFLS_VERSION = 1
SAMPLE_RATE = 16000
HOP_MS = 20
HOP_SAMPLES = SAMPLE_RATE * HOP_MS // 1000  # 320
WIN_SAMPLES = 512

# Preston Blair / df3::dfls::Viseme enum values
VISEME_X = 0  # closed rest
VISEME_A = 1  # M, B, P
VISEME_B = 2  # K, S, T, EE
VISEME_C = 3  # EH, AE
VISEME_D = 4  # AA wide open
VISEME_E = 5  # AO, ER rounded mid
VISEME_F = 6  # F, V fricative
VISEME_G = 7  # L liquid
VISEME_H = 8  # OW, UW narrow rounded

HANN = np.hanning(WIN_SAMPLES).astype(np.float32)
FREQS = np.fft.rfftfreq(WIN_SAMPLES, d=1.0 / SAMPLE_RATE)
MASK_B0 = (FREQS >= 80.0) & (FREQS < 320.0)
MASK_B1 = (FREQS >= 320.0) & (FREQS < 750.0)
MASK_B2 = (FREQS >= 750.0) & (FREQS < 1300.0)
MASK_B3 = (FREQS >= 1300.0) & (FREQS < 2800.0)
MASK_B4 = (FREQS >= 2800.0) & (FREQS <= 7500.0)


def decode_pcm_16k(audio_path: Path) -> np.ndarray:
    cmd = [
        "ffmpeg", "-v", "error", "-nostdin",
        "-i", str(audio_path),
        "-ac", "1", "-ar", str(SAMPLE_RATE),
        "-f", "s16le", "-",
    ]
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, check=False)
    if res.returncode != 0 or len(res.stdout) < 4:
        return np.zeros(0, dtype=np.float32)
    return np.frombuffer(res.stdout, dtype=np.int16).astype(np.float32) * (1.0 / 32768.0)


def classify_visemes(samples: np.ndarray) -> tuple[int, list[tuple[int, int]]]:
    if samples.size == 0:
        return 100, [(0, VISEME_X)]

    duration_ms = max(40, int(round(samples.size * 1000.0 / SAMPLE_RATE)))
    n_frames = max(1, (samples.size - WIN_SAMPLES) // HOP_SAMPLES + 1)
    if samples.size < WIN_SAMPLES:
        padded = np.zeros(WIN_SAMPLES, dtype=np.float32)
        padded[: samples.size] = samples
        samples = padded
        n_frames = 1

    # Strided frame matrix [n_frames, WIN_SAMPLES]
    stride = samples.strides[0]
    frames = np.lib.stride_tricks.as_strided(
        samples,
        shape=(n_frames, WIN_SAMPLES),
        strides=(HOP_SAMPLES * stride, stride),
    )

    rms = np.sqrt(np.mean(frames * frames, axis=1) + 1e-12)
    peak_95 = float(np.percentile(rms, 95)) if n_frames > 4 else float(np.max(rms))
    sil_thresh = max(0.012, peak_95 * 0.10)
    loud_thresh = max(sil_thresh * 2.2, peak_95 * 0.55)

    # Zero-crossing rate per frame
    signs = frames >= 0.0
    zcr = np.mean(signs[:, 1:] != signs[:, :-1], axis=1)

    # Vectorized rFFT power spectrum per frame
    spec = np.abs(np.fft.rfft(frames * HANN[None, :], axis=1)) ** 2
    b0 = np.sum(spec[:, MASK_B0], axis=1) + 1e-12
    b1 = np.sum(spec[:, MASK_B1], axis=1) + 1e-12
    b2 = np.sum(spec[:, MASK_B2], axis=1) + 1e-12
    b3 = np.sum(spec[:, MASK_B3], axis=1) + 1e-12
    b4 = np.sum(spec[:, MASK_B4], axis=1) + 1e-12
    btot = b0 + b1 + b2 + b3 + b4

    r0 = b0 / btot
    r1 = b1 / btot
    r2 = b2 / btot
    r3 = b3 / btot
    r4 = b4 / btot

    raw = np.zeros(n_frames, dtype=np.uint8)
    for i in range(n_frames):
        e = float(rms[i])
        if e < sil_thresh:
            raw[i] = VISEME_X
            continue

        z = float(zcr[i])
        if z > 0.26 or r4[i] > 0.34:
            raw[i] = VISEME_F if (e < loud_thresh and r4[i] > 0.25 and r3[i] < 0.32) else VISEME_B
            continue

        # Bilabial onset / nasal murmur right after silence or low-energy close
        prev_sil = (i == 0) or (rms[i - 1] < sil_thresh * 1.15)
        if prev_sil and r0[i] > 0.42 and e < loud_thresh * 0.85:
            raw[i] = VISEME_A
            continue

        if r2[i] >= 0.26 and e >= loud_thresh * 0.72:
            raw[i] = VISEME_D
        elif r3[i] >= 0.24 and r3[i] >= r1[i] * 0.85:
            raw[i] = VISEME_C if (e >= loud_thresh * 0.60 or r2[i] > 0.16) else VISEME_B
        elif r0[i] + r1[i] > 0.66:
            raw[i] = VISEME_H if (r0[i] > r1[i] * 0.75) else VISEME_E
        elif r2[i] >= r1[i] and r2[i] >= 0.18:
            raw[i] = VISEME_C
        elif r1[i] >= 0.22 and r3[i] >= 0.12:
            raw[i] = VISEME_G
        else:
            raw[i] = VISEME_E

    # Smooth 1-frame isolated spikes (20 ms glitches) while preserving crisp onsets
    smooth = raw.copy()
    for i in range(1, n_frames - 1):
        if raw[i] != raw[i - 1] and raw[i] != raw[i + 1] and raw[i - 1] == raw[i + 1]:
            smooth[i] = raw[i - 1]

    # Run-length encode into monotonic cues
    cues: list[tuple[int, int]] = []
    last_v = -1
    for i in range(n_frames):
        v = int(smooth[i])
        if v != last_v:
            t_ms = min(duration_ms, i * HOP_MS)
            cues.append((t_ms, v))
            last_v = v

    if not cues:
        cues = [(0, VISEME_X)]
    elif cues[-1][1] != VISEME_X:
        cues.append((duration_ms, VISEME_X))

    return duration_ms, cues


def encode_dfls(duration_ms: int, cues: list[tuple[int, int]]) -> bytes:
    header = struct.pack("<4sIII", DFLS_MAGIC, DFLS_VERSION, duration_ms, len(cues))
    body = b"".join(struct.pack("<IB3x", t_ms, vis) for t_ms, vis in cues)
    return header + body


def process_one(audio_path: Path, sound_root: Path, lipsync_root: Path, overwrite: bool) -> tuple[str, int]:
    rel = audio_path.relative_to(sound_root)
    out_path = (lipsync_root / rel).with_suffix(".dfls")
    if not overwrite and out_path.is_file() and out_path.stat().st_size >= 24:
        return "skipped", 0
    samples = decode_pcm_16k(audio_path)
    duration_ms, cues = classify_visemes(samples)
    out_path.parent.mkdir(parents=True, exist_ok=True)
    out_path.write_bytes(encode_dfls(duration_ms, cues))
    return "written", len(cues)


def main() -> int:
    ap = argparse.ArgumentParser(description="Generate binary .dfls lip-sync tracks for EF1 voice files.")
    ap.add_argument("--data", type=Path, default=Path("/home/ivan/eliteforce/data/ef1"))
    ap.add_argument("--workers", type=int, default=min(12, os.cpu_count() or 8))
    ap.add_argument("--overwrite", action="store_true")
    ap.add_argument("--limit", type=int, default=0)
    args = ap.parse_args()

    sound_root = args.data / "sound"
    lipsync_root = args.data / "lipsync"
    sources: list[Path] = []
    for sub in ("voice", "vox_d"):
        base = sound_root / sub
        if not base.is_dir():
            continue
        for p in sorted(base.rglob("*")):
            if p.is_file() and p.suffix.lower() in (".mp3", ".wav", ".ogg"):
                sources.append(p)
    if args.limit > 0:
        sources = sources[: args.limit]

    t0 = time.monotonic()
    written = 0
    skipped = 0
    failed = 0
    total_cues = 0

    with ThreadPoolExecutor(max_workers=max(1, args.workers)) as pool:
        futs = {pool.submit(process_one, p, sound_root, lipsync_root, args.overwrite): p for p in sources}
        for fut in as_completed(futs):
            try:
                status, nc = fut.result()
                if status == "written":
                    written += 1
                    total_cues += nc
                else:
                    skipped += 1
            except Exception as exc:
                failed += 1
                print(f"ERROR {futs[fut]}: {exc}", file=sys.stderr)

    dt = time.monotonic() - t0
    avg_cues = (total_cues / written) if written else 0.0
    print(
        f"ef1_gen_lipsync: total={len(sources)} written={written} skipped={skipped} "
        f"failed={failed} avg_cues={avg_cues:.1f} elapsed={dt:.1f}s"
    )
    return 1 if failed else 0


if __name__ == "__main__":
    raise SystemExit(main())
