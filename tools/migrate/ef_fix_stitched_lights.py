#!/usr/bin/env python3
"""FIX-01: Restore pristine KHR_lights_punctual intensities in stitched scene.glb
files (undoing the 54.35^2x Blender glTF import/RAW-export dimming), recompile
.dfw (preserving Blender UV1 unwraps and nav), and rebake HDR .dfl lightmaps.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile
import time

sys.path.insert(0, str(Path(__file__).resolve().parent))
from ef_stitch_all import restore_glb_lights

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
DATA_ROOT = Path("/home/ivan/eliteforce/data")
BUILD_DIR = Path("/home/ivan/eliteforcebuild")
GROUPS_JSON = REPO_ROOT / "tools/migrate/ef_stitch_groups.json"
BAKE_PY = REPO_ROOT / "tools/migrate/ef_batch_bake.py"
RETAIL_EF2 = Path("/mnt/f/eliteforce/retail/ef2/base")
RETAIL_EF1 = Path("/mnt/f/eliteforce/retail/ef1/BaseEF")


def read_glb_chunks(path: Path) -> tuple[dict, bytes]:
    data = path.read_bytes()
    if len(data) < 20 or data[:4] != b"glTF":
        raise ValueError(f"Not a GLB file: {path}")
    jlen = struct.unpack_from("<I", data, 12)[0]
    jtype = data[16:20]
    if jtype != b"JSON":
        raise ValueError(f"Missing JSON chunk in {path}")
    gltf = json.loads(data[20 : 20 + jlen].decode("utf-8"))
    rest = data[20 + jlen :]
    return gltf, rest


def write_glb_chunks(path: Path, gltf: dict, rest: bytes) -> None:
    jbytes = json.dumps(gltf, separators=(",", ":"), ensure_ascii=True).encode("utf-8")
    pad = (-len(jbytes)) % 4
    if pad:
        jbytes += b" " * pad
    total_len = 12 + 8 + len(jbytes) + len(rest)
    hdr = struct.pack("<4sII", b"glTF", 2, total_len)
    jhdr = struct.pack("<I4s", len(jbytes), b"JSON")
    tmp = path.with_suffix(".glb.tmp")
    tmp.write_bytes(hdr + jhdr + jbytes + rest)
    tmp.replace(path)


def run_checked(cmd: list[str], label: str) -> str:
    res = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    if res.returncode != 0:
        tail = "\n".join(res.stdout.splitlines()[-20:])
        raise RuntimeError(f"{label} failed (rc={res.returncode}):\n{tail}")
    return res.stdout


def fix_world(game: str, group: dict, args) -> dict:
    wid = group["id"]
    maps = group["maps"]
    src_game = group.get("source", game)
    is_hub = bool(group.get("hub", False))
    hub_decks = int(group.get("hubDecks", 0))
    retail = RETAIL_EF1 if src_game == "ef1" else RETAIL_EF2

    groot = DATA_ROOT / game
    src_dir = groot / "level/src" / wid
    scene_glb = src_dir / "scene.glb"
    dfw_path = groot / "level" / f"{wid}.dfw"
    nav_path = groot / "level" / f"{wid}.dfnav"

    if not scene_glb.is_file():
        raise FileNotFoundError(f"Missing {scene_glb}")

    t0 = time.monotonic()
    with tempfile.TemporaryDirectory(prefix=f"ef_lits_{wid}_") as td:
        tmp_src = Path(td)
        stitch_cmd = [
            str(BUILD_DIR / "df3migrate"), "stitch",
            "--retail", str(retail),
            "--maps", ",".join(maps),
            "--out-name", wid,
            "--out-src", str(tmp_src),
            "--skip-compile",
        ]
        if src_game == "ef1":
            stitch_cmd.append("--ef1")
        if is_hub:
            stitch_cmd.append("--hub")
            if hub_decks > 0:
                stitch_cmd.extend(["--hub-decks", str(hub_decks)])
        run_checked(stitch_cmd, f"stitch {game}/{wid}")

        orig_gltf, _ = read_glb_chunks(tmp_src / "scene.glb")
        new_manifest = json.loads((tmp_src / "stitch_manifest.json").read_text(encoding="utf-8"))
        new_level_src = (tmp_src / "level.src").read_text(encoding="utf-8")

    # Guard against offset drift between existing Blender geometry and new df3migrate stitch layout.
    old_manifest_path = src_dir / "stitch_manifest.json"
    if old_manifest_path.is_file():
        old_manifest = json.loads(old_manifest_path.read_text(encoding="utf-8"))
        old_parts = old_manifest.get("parts", [])
        new_parts = new_manifest.get("parts", [])
        if len(old_parts) == len(new_parts):
            for op, np_ in zip(old_parts, new_parts):
                oo = op.get("offset", [0, 0, 0])
                no = np_.get("offset", [0, 0, 0])
                if any(abs(float(oo[k]) - float(no[k])) > 1.0 for k in range(3)):
                    raise RuntimeError(
                        f"Part {op.get('index')} ({op.get('map')}) offset shifted {oo} -> {no}; "
                        f"run ef_stitch_all.py --worlds {wid} instead"
                    )

    curr_gltf, _ = read_glb_chunks(scene_glb)
    curr_lights = curr_gltf.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", [])
    old_vals = sorted(float(lt.get("intensity", 0.0)) for lt in curr_lights) if curr_lights else [0.0]
    old_med = old_vals[len(old_vals) // 2]

    _, new_count = restore_glb_lights(scene_glb, orig_gltf)
    orig_lights = orig_gltf.get("extensions", {}).get("KHR_lights_punctual", {}).get("lights", [])
    new_vals = sorted(float(lt.get("intensity", 0.0)) for lt in orig_lights) if orig_lights else [0.0]
    new_med = new_vals[len(new_vals) // 2]
    patched = new_count

    # Sync sky lines in level.src (e.g., zeroed zenith/horizon on dark/portal skies).
    new_sky_lines = [ln for ln in new_level_src.splitlines() if ln.startswith("sky ")]
    lsrc_path = src_dir / "level.src"
    if lsrc_path.is_file() and new_sky_lines:
        old_lines = lsrc_path.read_text(encoding="utf-8").splitlines()
        out_lines = []
        sky_idx = 0
        for ln in old_lines:
            if ln.startswith("sky ") and sky_idx < len(new_sky_lines):
                out_lines.append(new_sky_lines[sky_idx])
                sky_idx += 1
            else:
                out_lines.append(ln)
        lsrc_path.write_text("\n".join(out_lines) + "\n", encoding="utf-8")

    # Recompile .dfw (keeping existing .dfnav intact if present unless --regen-nav)
    conv_cmd = [
        str(BUILD_DIR / "df3convert"), "level",
        "--in", str(src_dir),
        "--out", str(dfw_path),
    ]
    if args.regen_nav or not nav_path.is_file():
        conv_cmd.extend(["--nav-out", str(nav_path)])
    run_checked(conv_cmd, f"convert {game}/{wid}")

    bake_info = "skipped"
    if not args.skip_bake:
        bake_cmd = [
            sys.executable, str(BAKE_PY),
            "--game", game,
            "--asset-game", src_game,
            "--preset", args.preset,
            "--threads", str(args.threads),
            "--maps", wid,
            "--force",
        ]
        out_bake = run_checked(bake_cmd, f"bake {game}/{wid}")
        lines = [l.strip() for l in out_bake.splitlines() if l.strip()]
        bake_info = lines[-1] if lines else "ok"

    dt = time.monotonic() - t0
    print(
        f"  OK {game}/{wid:26s} lights={patched}/{len(curr_lights)} "
        f"med={old_med:.5f}->{new_med:.2f} ({dt:.1f}s) {bake_info}",
        flush=True,
    )
    return {"world": f"{game}/{wid}", "patched": patched, "old_med": old_med, "new_med": new_med, "sec": round(dt, 1)}


def main() -> int:
    ap = argparse.ArgumentParser(description="FIX-01: restore true LITS intensities and rebake stitched worlds.")
    ap.add_argument("--game", choices=["ef1", "ef2", "all"], default="all")
    ap.add_argument("--worlds", default="", help="Comma-separated world IDs")
    ap.add_argument("--preset", choices=["draft", "final"], default="draft")
    ap.add_argument("--threads", type=int, default=min(12, os.cpu_count() or 8))
    ap.add_argument("--skip-bake", action="store_true")
    ap.add_argument("--regen-nav", action="store_true")
    args = ap.parse_args()

    groups = json.loads(GROUPS_JSON.read_text(encoding="utf-8"))
    subset = {x.strip().lower() for x in args.worlds.split(",") if x.strip()} if args.worlds else None

    targets = []
    for game in ("ef2", "ef1"):
        if args.game not in ("all", game):
            continue
        for g in groups.get(game, []):
            if subset and g["id"].lower() not in subset:
                continue
            targets.append((game, g))

    t0 = time.monotonic()
    fails = 0
    for game, g in targets:
        try:
            fix_world(game, g, args)
        except Exception as exc:
            fails += 1
            print(f"  FAIL {game}/{g['id']}: {exc}", file=sys.stderr, flush=True)
    print(f"ef_fix_stitched_lights: done={len(targets)-fails}/{len(targets)} fails={fails} total={time.monotonic()-t0:.1f}s")
    return 1 if fails else 0


if __name__ == "__main__":
    raise SystemExit(main())
