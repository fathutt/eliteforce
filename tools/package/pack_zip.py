#!/usr/bin/env python3
"""
VFS-02 / PKG-01: Standalone 4096-byte-aligned ZIP packer for DF1/DF2/DF3.

Writes standard PKWARE ZIP archives readable by df3::ZipPack, Python zipfile,
7-Zip, and Windows Explorer, with deterministic ordering/timestamps and
4096-byte local-payload alignment on all STORE entries (for zero-copy mmap).

Usage:
  pack_zip.py pack <input_dir> <output.zip>
  pack_zip.py verify <archive.zip>
  pack_zip.py embed-cpp <input_dir> <output.cpp> [--symbol df3_embedded_assets_zip]
"""

import argparse
import os
import struct
import sys
import zipfile
import zlib

ALIGN = 4096
EXTRA_PAD_ID = 0xD3DF

# Binary / already-compressed formats stay STORE (method 0) aligned to 4096 bytes.
STORE_EXTS = {
    ".ktx2", ".ogg", ".mp3", ".webm", ".wav", ".roq",
    ".dfw", ".dfl", ".dfo", ".dfnav", ".dfmap", ".dfls",
    ".pak", ".dffont", ".png", ".jpg", ".jpeg", ".tga", ".bin",
}

# Fixed deterministic DOS date/time: 1980-01-01 00:00:00 (BENCH-02 reproducible).
DOS_TIME = 0
DOS_DATE = (0 << 9) | (1 << 5) | 1


def should_store(rel_posix: str, raw_size: int) -> bool:
    if raw_size == 0:
        return True
    ext = os.path.splitext(rel_posix)[1].lower()
    return ext in STORE_EXTS


def build_aligned_zip_bytes(input_dir: str) -> tuple[bytes, int, int]:
    """Pack input_dir into a deterministic 4096-aligned ZIP byte buffer."""
    entries = []
    for root, dirs, files in os.walk(input_dir):
        dirs.sort()
        files.sort()
        for fn in files:
            full = os.path.join(root, fn)
            rel = os.path.relpath(full, input_dir).replace(os.sep, "/")
            entries.append((rel, full))
    entries.sort(key=lambda x: x[0])

    out = bytearray()
    central = bytearray()
    store_count = 0
    deflate_count = 0

    for rel, full in entries:
        with open(full, "rb") as f:
            raw = f.read()
        name_bytes = rel.encode("utf-8")
        crc = zlib.crc32(raw) & 0xFFFFFFFF
        uncomp_size = len(raw)

        if should_store(rel, uncomp_size):
            method = 0
            payload = raw
            store_count += 1
        else:
            co = zlib.compressobj(level=6, method=zlib.DEFLATED, wbits=-15)
            comp = co.compress(raw) + co.flush()
            if len(comp) < uncomp_size:
                method = 8
                payload = comp
                deflate_count += 1
            else:
                method = 0
                payload = raw
                store_count += 1

        comp_size = len(payload)
        local_offset = len(out)

        extra = b""
        if method == 0 and uncomp_size > 0:
            base_off = local_offset + 30 + len(name_bytes)
            rem = base_off % ALIGN
            if rem != 0:
                pad = ALIGN - rem
                if pad < 4:
                    pad += ALIGN
                extra = struct.pack("<HH", EXTRA_PAD_ID, pad - 4) + (b"\x00" * (pad - 4))
            assert (base_off + len(extra)) % ALIGN == 0

        # Local file header
        out += struct.pack(
            "<IHHHHHIIIHH",
            0x04034B50,
            20,  # version needed: 2.0
            0,   # flags
            method,
            DOS_TIME,
            DOS_DATE,
            crc,
            comp_size,
            uncomp_size,
            len(name_bytes),
            len(extra),
        )
        out += name_bytes
        out += extra
        out += payload

        # Central directory entry
        central += struct.pack(
            "<IHHHHHHIIIHHHHHII",
            0x02014B50,
            20,  # version made by
            20,  # version needed
            0,   # flags
            method,
            DOS_TIME,
            DOS_DATE,
            crc,
            comp_size,
            uncomp_size,
            len(name_bytes),
            0,   # extra len in CD
            0,   # comment len
            0,   # disk start
            0,   # internal attrs
            0,   # external attrs
            local_offset,
        )
        central += name_bytes

    cd_offset = len(out)
    out += central
    cd_size = len(central)

    # End of Central Directory (EOCD)
    out += struct.pack(
        "<IHHHHIIH",
        0x06054B50,
        0,
        0,
        len(entries),
        len(entries),
        cd_size,
        cd_offset,
        0,
    )
    return bytes(out), store_count, deflate_count


def verify_zip(archive_path: str) -> int:
    with zipfile.ZipFile(archive_path, "r") as zf:
        bad = zf.testzip()
        if bad is not None:
            print(f"ERROR: CRC mismatch in {archive_path}: {bad}", file=sys.stderr)
            return 1
        infos = zf.infolist()

    raw = open(archive_path, "rb").read()
    unaligned = 0
    store_cnt = 0
    for info in infos:
        if info.compress_type == zipfile.ZIP_STORED and info.file_size > 0:
            store_cnt += 1
            off = info.header_offset
            sig, = struct.unpack_from("<I", raw, off)
            assert sig == 0x04034B50
            nlen, elen = struct.unpack_from("<HH", raw, off + 26)
            data_off = off + 30 + nlen + elen
            if data_off % ALIGN != 0:
                print(
                    f"ERROR: STORE entry {info.filename} data_off={data_off} not {ALIGN}-aligned",
                    file=sys.stderr,
                )
                unaligned += 1
    if unaligned:
        return 1
    print(f"OK: {archive_path}: {len(infos)} entries ({store_cnt} STORE, all {ALIGN}-aligned), CRC verified")
    return 0


def write_embed_cpp(data: bytes, out_cpp: str, symbol: str) -> None:
    lines = [
        "// Generated by tools/package/pack_zip.py (PKG-01). Do not edit.",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        f'extern "C" alignas(4096) const uint8_t {symbol}[] = {{',
    ]
    if not data:
        lines.append("  0x00")
    else:
        for i in range(0, len(data), 16):
            chunk = data[i : i + 16]
            lines.append("  " + ",".join(f"0x{b:02x}" for b in chunk) + ",")
    lines.append("};")
    lines.append(f'extern "C" const size_t {symbol}_size = {len(data)}u;')
    lines.append("")
    content = "\n".join(lines)

    os.makedirs(os.path.dirname(os.path.abspath(out_cpp)), exist_ok=True)
    if os.path.exists(out_cpp):
        with open(out_cpp, "r", encoding="utf-8") as f:
            if f.read() == content:
                return
    with open(out_cpp, "w", encoding="utf-8", newline="\n") as f:
        f.write(content)


def main() -> int:
    ap = argparse.ArgumentParser(description="4096-aligned ZIP packer (VFS-02 / PKG-01)")
    sub = ap.add_subparsers(dest="cmd", required=True)

    p_pack = sub.add_parser("pack", help="Pack directory into 4096-aligned .zip")
    p_pack.add_argument("input_dir")
    p_pack.add_argument("output_zip")

    p_ver = sub.add_parser("verify", help="Verify ZIP CRCs and 4096 STORE alignment")
    p_ver.add_argument("archive_zip")

    p_emb = sub.add_parser("embed-cpp", help="Pack directory and emit C++ byte array")
    p_emb.add_argument("input_dir")
    p_emb.add_argument("output_cpp")
    p_emb.add_argument("--symbol", default="df3_embedded_assets_zip")

    args = ap.parse_args()
    if args.cmd == "pack":
        data, st, df = build_aligned_zip_bytes(args.input_dir)
        os.makedirs(os.path.dirname(os.path.abspath(args.output_zip)), exist_ok=True)
        with open(args.output_zip, "wb") as f:
            f.write(data)
        print(f"packed {args.output_zip}: {len(data)} bytes ({st} STORE, {df} DEFLATE)")
        return 0
    if args.cmd == "verify":
        return verify_zip(args.archive_zip)
    if args.cmd == "embed-cpp":
        if os.path.isdir(args.input_dir):
            data, st, df = build_aligned_zip_bytes(args.input_dir)
        else:
            data, st, df = b"", 0, 0
        write_embed_cpp(data, args.output_cpp, args.symbol)
        print(f"embedded {args.output_cpp}: {len(data)} bytes ({st} STORE, {df} DEFLATE)")
        return 0
    return 1


if __name__ == "__main__":
    sys.exit(main())
