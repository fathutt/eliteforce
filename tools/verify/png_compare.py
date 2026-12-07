#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# ===========================================================================
"""Stdlib-only PNG comparator for lavapipe reference frames (BEN-110).

No Pillow/NumPy required (CI vulkan-baseline only ships Python stdlib).
Decodes 8-bit RGB/RGBA PNGs (filter types 0..4), computes RGB MAE, RMSE,
outlier pixel fraction, and mean luma shift, and optionally writes a 3x-boosted
RGB diff PNG when frames diverge.
"""

from __future__ import annotations

import argparse
import math
import struct
import sys
import zlib
from pathlib import Path

PNG_SIG = b"\x89PNG\r\n\x1a\n"


def _paeth(a: int, b: int, c: int) -> int:
    p = a + b - c
    pa = abs(p - a)
    pb = abs(p - b)
    pc = abs(p - c)
    if pa <= pb and pa <= pc:
        return a
    if pb <= pc:
        return b
    return c


def read_png_rgb(path: Path) -> tuple[int, int, bytearray]:
    raw = path.read_bytes()
    if not raw.startswith(PNG_SIG):
        raise ValueError(f"{path}: not a PNG file")

    pos = 8
    width = height = bit_depth = color_type = 0
    idat = bytearray()
    while pos + 8 <= len(raw):
        length, ctype = struct.unpack(">I4s", raw[pos : pos + 8])
        pos += 8
        data = raw[pos : pos + length]
        pos += length + 4  # skip CRC
        if ctype == b"IHDR":
            width, height, bit_depth, color_type, comp, filt, interlace = struct.unpack(">IIBBBBB", data)
            if bit_depth != 8 or comp != 0 or filt != 0 or interlace != 0:
                raise ValueError(
                    f"{path}: unsupported PNG format (bit_depth={bit_depth}, interlace={interlace})"
                )
            if color_type not in (2, 6):
                raise ValueError(f"{path}: unsupported color_type={color_type} (need RGB=2 or RGBA=6)")
        elif ctype == b"IDAT":
            idat.extend(data)
        elif ctype == b"IEND":
            break

    if width <= 0 or height <= 0:
        raise ValueError(f"{path}: missing IHDR")

    bpp = 3 if color_type == 2 else 4
    stride = width * bpp
    decomp = zlib.decompress(bytes(idat))
    expected = height * (stride + 1)
    if len(decomp) != expected:
        raise ValueError(f"{path}: decompressed size {len(decomp)} != {expected}")

    prev = bytearray(stride)
    rgb = bytearray(width * height * 3)
    out_pos = 0
    in_pos = 0
    for _ in range(height):
        ftype = decomp[in_pos]
        in_pos += 1
        row = bytearray(decomp[in_pos : in_pos + stride])
        in_pos += stride
        if ftype == 1:  # Sub
            for i in range(bpp, stride):
                row[i] = (row[i] + row[i - bpp]) & 0xFF
        elif ftype == 2:  # Up
            for i in range(stride):
                row[i] = (row[i] + prev[i]) & 0xFF
        elif ftype == 3:  # Average
            for i in range(stride):
                left = row[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + ((left + prev[i]) >> 1)) & 0xFF
        elif ftype == 4:  # Paeth
            for i in range(stride):
                a = row[i - bpp] if i >= bpp else 0
                b = prev[i]
                c = prev[i - bpp] if i >= bpp else 0
                row[i] = (row[i] + _paeth(a, b, c)) & 0xFF
        elif ftype != 0:
            raise ValueError(f"{path}: unknown PNG filter type {ftype}")

        if bpp == 3:
            rgb[out_pos : out_pos + stride] = row
            out_pos += stride
        else:
            for x in range(width):
                si = x * 4
                rgb[out_pos] = row[si]
                rgb[out_pos + 1] = row[si + 1]
                rgb[out_pos + 2] = row[si + 2]
                out_pos += 3
        prev = row

    return width, height, rgb


def write_png_rgb(path: Path, width: int, height: int, rgb: bytes | bytearray) -> None:
    def chunk(ctype: bytes, payload: bytes) -> bytes:
        crc = zlib.crc32(ctype + payload) & 0xFFFFFFFF
        return struct.pack(">I", len(payload)) + ctype + payload + struct.pack(">I", crc)

    raw = bytearray()
    stride = width * 3
    for y in range(height):
        raw.append(0)  # filter None
        raw.extend(rgb[y * stride : (y + 1) * stride])

    ihdr = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    out = PNG_SIG + chunk(b"IHDR", ihdr) + chunk(b"IDAT", zlib.compress(bytes(raw), 6)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(out)


def compare_rgb(
    w: int,
    h: int,
    ref_rgb: bytearray,
    got_rgb: bytearray,
    pixel_thresh: int,
    make_diff: bool = False,
) -> tuple[dict[str, float], bytearray | None]:
    npix = w * h
    sum_abs = 0
    sum_sq = 0
    over = 0
    sum_luma_ref = 0.0
    sum_luma_got = 0.0
    diff = bytearray(npix * 3) if make_diff else None

    for i in range(0, npix * 3, 3):
        r0, g0, b0 = ref_rgb[i], ref_rgb[i + 1], ref_rgb[i + 2]
        r1, g1, b1 = got_rgb[i], got_rgb[i + 1], got_rgb[i + 2]
        dr = abs(r1 - r0)
        dg = abs(g1 - g0)
        db = abs(b1 - b0)
        sum_abs += dr + dg + db
        sum_sq += dr * dr + dg * dg + db * db
        if max(dr, dg, db) > pixel_thresh:
            over += 1
        sum_luma_ref += 0.2126 * r0 + 0.7152 * g0 + 0.0722 * b0
        sum_luma_got += 0.2126 * r1 + 0.7152 * g1 + 0.0722 * b1
        if diff is not None:
            diff[i] = min(255, dr * 3)
            diff[i + 1] = min(255, dg * 3)
            diff[i + 2] = min(255, db * 3)

    nchan = npix * 3
    metrics = {
        "mae": sum_abs / nchan,
        "rmse": math.sqrt(sum_sq / nchan),
        "frac": over / npix,
        "luma_ref": sum_luma_ref / npix,
        "luma_got": sum_luma_got / npix,
    }
    return metrics, diff


def _self_test() -> int:
    import tempfile

    with tempfile.TemporaryDirectory(prefix="df3_png_cmp_") as td:
        p0 = Path(td) / "a.png"
        p1 = Path(td) / "b.png"
        w, h = 16, 12
        img_a = bytearray([((x * 13 + y * 7) & 0xFF) for y in range(h) for x in range(w) for _ in range(3)])
        img_b = bytearray(min(255, v + 10) for v in img_a)
        write_png_rgb(p0, w, h, img_a)
        write_png_rgb(p1, w, h, img_b)

        w0, h0, d0 = read_png_rgb(p0)
        w1, h1, d1 = read_png_rgb(p1)
        assert (w0, h0) == (w, h) and (w1, h1) == (w, h)
        assert d0 == img_a and d1 == img_b

        m_same, _ = compare_rgb(w, h, d0, d0, 12)
        assert m_same["mae"] == 0.0 and m_same["rmse"] == 0.0 and m_same["frac"] == 0.0

        m_shift, _ = compare_rgb(w, h, d0, d1, 8)
        assert m_shift["mae"] > 8.0 and m_shift["frac"] > 0.8
    print("png_compare self-test: PASS")
    return 0


def main(argv: list[str]) -> int:
    ap = argparse.ArgumentParser(description="Compare two PNG frames with tolerance.")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("ref", nargs="?")
    ap.add_argument("got", nargs="?")
    ap.add_argument("--max-mae", type=float, default=2.5)
    ap.add_argument("--max-rmse", type=float, default=5.0)
    ap.add_argument("--max-frac", type=float, default=0.015)
    ap.add_argument("--pixel-thresh", type=int, default=12)
    ap.add_argument("--diff-out", type=str, default="")
    args = ap.parse_args(argv)

    if args.self_test:
        return _self_test()
    if not args.ref or not args.got:
        ap.error("ref and got paths are required")

    ref_path = Path(args.ref)
    got_path = Path(args.got)
    w0, h0, rgb0 = read_png_rgb(ref_path)
    w1, h1, rgb1 = read_png_rgb(got_path)
    if (w0, h0) != (w1, h1):
        print(f"FAIL {ref_path.name}: size mismatch ref={w0}x{h0} got={w1}x{h1}", file=sys.stderr)
        return 1

    m, diff = compare_rgb(w0, h0, rgb0, rgb1, args.pixel_thresh, make_diff=bool(args.diff_out))
    ok = m["mae"] <= args.max_mae and m["rmse"] <= args.max_rmse and m["frac"] <= args.max_frac
    tag = "PASS" if ok else "FAIL"
    print(
        f"{tag} {ref_path.name}: mae={m['mae']:.2f}/{args.max_mae} "
        f"rmse={m['rmse']:.2f}/{args.max_rmse} "
        f"over({args.pixel_thresh})={m['frac']*100:.2f}%/{args.max_frac*100:.2f}% "
        f"luma={m['luma_ref']:.1f}->{m['luma_got']:.1f}"
    )
    if not ok and diff is not None and args.diff_out:
        write_png_rgb(Path(args.diff_out), w0, h0, diff)
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
