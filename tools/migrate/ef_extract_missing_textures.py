#!/usr/bin/env python3
"""FIX-01: Extract all missing textures referenced by data/{ef1,ef2}/**/*.dfm
from read-only retail PK3 archives (.dds/.tga/.jpg/.png) into .png + .ktx2.
"""

from __future__ import annotations

import argparse
from concurrent.futures import ThreadPoolExecutor
import io
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import zipfile

from PIL import Image

DATA_ROOT = Path("/home/ivan/eliteforce/data")
BUILD_DIR = Path("/home/ivan/eliteforcebuild")
RETAIL_ROOTS = {
    "ef2": Path("/mnt/f/eliteforce/retail/ef2/base"),
    "ef1": Path("/mnt/f/eliteforce/retail/ef1/BaseEF"),
}


def canonical_stem(raw: str) -> str:
    s = raw.strip().strip('"').replace("\\", "/")
    if s.startswith("/"):
        s = s[1:]
    for ext in (".tga", ".dds", ".png", ".jpg", ".jpeg", ".ktx2", ".bmp"):
        if s.lower().endswith(ext):
            s = s[: -len(ext)]
            break
    low = s.lower()
    if low.startswith("textures/"):
        s = "texture/" + s[9:]
    elif low.startswith("models/"):
        s = "model/" + s[7:]
    elif low.startswith("sprites/"):
        s = "sprite/" + s[8:]
    elif low.startswith("effects/"):
        s = "effect/" + s[8:]
    return s


def build_pk3_index(retail_dir: Path) -> dict[str, tuple[Path, str]]:
    """Map canonical lowercase stem -> (pk3_path, member_name), higher pak wins."""
    idx: dict[str, tuple[Path, str]] = {}
    if not retail_dir.is_dir():
        return idx
    for pk in sorted(retail_dir.glob("*.pk3")):
        with zipfile.ZipFile(pk) as zf:
            for nm in zf.namelist():
                low = nm.lower()
                if not low.endswith((".dds", ".tga", ".jpg", ".jpeg", ".png")):
                    continue
                st = canonical_stem(nm).lower()
                idx[st] = (pk, nm)
    return idx


def decode_to_png(raw: bytes, ext: str, dst_png: Path) -> bool:
    dst_png.parent.mkdir(parents=True, exist_ok=True)
    # Try Pillow first (handles TGA/JPG/PNG and many DDS cleanly)
    try:
        im = Image.open(io.BytesIO(raw))
        im.load()
        mode = "RGBA" if ("A" in im.getbands()) else "RGB"
        im.convert(mode).save(dst_png)
        return True
    except Exception:
        pass
    # Fallback to ffmpeg (handles DXT3/DXT5 DDS formats Pillow may reject)
    with tempfile.NamedTemporaryFile(suffix=ext, delete=False) as tf:
        tf.write(raw)
        tmp_in = Path(tf.name)
    try:
        res = subprocess.run(
            ["ffmpeg", "-y", "-v", "error", "-i", str(tmp_in), str(dst_png)],
            stdout=subprocess.DEVNULL,
            stderr=subprocess.DEVNULL,
            check=False,
        )
        return res.returncode == 0 and dst_png.is_file()
    finally:
        tmp_in.unlink(missing_ok=True)


def main() -> int:
    ap = argparse.ArgumentParser(description="Extract missing DFM textures from retail PK3s to PNG + KTX2.")
    ap.add_argument("--jobs", type=int, default=min(12, os.cpu_count() or 8))
    args = ap.parse_args()

    pk3_idx = {g: build_pk3_index(r) for g, r in RETAIL_ROOTS.items()}
    shared = DATA_ROOT / "shared"
    extracted: list[Path] = []
    still_missing = 0

    for game in ("ef2", "ef1"):
        root = DATA_ROOT / game
        missing: set[str] = set()
        for dfm in root.rglob("*.dfm"):
            txt = dfm.read_text(encoding="utf-8", errors="ignore")
            for m in re.finditer(r"^\s*(?:map|albedo|normal|orm|clampmap)\s*:\s*([^\s#]+)", txt, re.M | re.I):
                val = m.group(1).strip('"')
                if val.startswith(("$", "*")):
                    continue
                st = canonical_stem(val)
                if not st:
                    continue
                found = False
                for r2 in (root, DATA_ROOT / "ef2", shared):
                    if (r2 / (st + ".png")).is_file() or (r2 / (st + ".ktx2")).is_file():
                        found = True
                        break
                if not found:
                    missing.add(st)

        # Also check well-known EF2/EF1 transporter & shaderfx stems directly referenced by DFWs
        if game == "ef2":
            for extra in ("texture/lcars/lcars_transporter-1b", "texture/shaderfx/hall-steptrim01glow",
                          "texture/shaderfx/lcars_transporter-1cglow"):
                if not (root / (extra + ".png")).is_file():
                    missing.add(extra)

        hit = 0
        for st in sorted(missing):
            key = st.lower()
            entry = pk3_idx[game].get(key)
            if entry is None and game == "ef1":
                entry = pk3_idx["ef2"].get(key)
            if entry is None:
                still_missing += 1
                continue
            pk, nm = entry
            with zipfile.ZipFile(pk) as zf:
                raw = zf.read(nm)
            dst_png = root / (st + ".png")
            if decode_to_png(raw, Path(nm).suffix.lower(), dst_png):
                extracted.append(dst_png)
                hit += 1
        print(f"{game}: scanned missing={len(missing)} extracted={hit}")

    # Compile all newly extracted PNGs to KTX2
    conv = BUILD_DIR / "df3convert"
    ok = fail = 0
    if extracted:
        def do_ktx(p: Path) -> bool:
            out = p.with_suffix(".ktx2")
            r = subprocess.run([str(conv), "texture", "--in", str(p), "--out", str(out)],
                               stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
            return r.returncode == 0 and out.is_file()

        with ThreadPoolExecutor(max_workers=max(1, args.jobs)) as pool:
            for res in pool.map(do_ktx, extracted):
                if res:
                    ok += 1
                else:
                    fail += 1
    print(f"ef_extract_missing_textures: extracted={len(extracted)} ktx2={ok}/{ok+fail} unrecoverable={still_missing}")
    return 1 if fail else 0


if __name__ == "__main__":
    raise SystemExit(main())
