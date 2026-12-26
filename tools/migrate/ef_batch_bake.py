#!/usr/bin/env python3
"""LGT-01: Batch HDR lightmap + directional deluxe + IBL .ktx2 baker for EF2 and EF1
using df3bake, safely preserving retail .dfl fallback for utility maps with 0 lights."""

import argparse
import glob
import os
import re
import subprocess
import sys
import time

BAKE_BIN = "/home/ivan/eliteforcebuild/df3bake"
DATA_ROOT = "/home/ivan/eliteforce/data"


def bake_one(game: str, asset_game: str, dfw_path: str, preset: str, threads: int, force: bool):
    level_dir = os.path.join(DATA_ROOT, game, "level")
    rel = os.path.relpath(dfw_path, level_dir)
    map_name = os.path.splitext(rel)[0]
    dfl_path = os.path.join(DATA_ROOT, game, "light", map_name + ".dfl")
    os.makedirs(os.path.dirname(dfl_path), exist_ok=True)
    tmp_dfl = dfl_path + ".tmp"

    cmd = [
        BAKE_BIN, dfw_path, "-o", tmp_dfl,
        "--preset", preset,
        "--data-dir", DATA_ROOT,
        "--game", asset_game,
        "--threads", str(threads),
    ]
    r = subprocess.run(cmd, capture_output=True, text=True)
    out = r.stdout + "\n" + r.stderr
    if r.returncode != 0 or not os.path.exists(tmp_dfl):
        if os.path.exists(tmp_dfl):
            os.unlink(tmp_dfl)
        return map_name, "fail", out.strip().splitlines()[-1] if out.strip() else f"rc={r.returncode}"

    # Verify the map actually had light sources so zero-light utility/test maps keep retail .dfl.
    m_lights = re.search(r"lights=(\d+)", out)
    m_peak = re.search(r"peak_lm=([0-9.]+)", out)
    lights = int(m_lights.group(1)) if m_lights else 0
    peak_lm = float(m_peak.group(1)) if m_peak else 0.0
    if not force and lights == 0 and peak_lm < 0.05 and os.path.exists(dfl_path):
        os.unlink(tmp_dfl)
        return map_name, "keep_retail", f"lights=0 peak={peak_lm:.2f}"

    os.replace(tmp_dfl, dfl_path)
    # Move companion IBL .ktx2 if df3bake wrote it beside tmp_dfl.
    for ktx in glob.glob(dfl_path + ".tmp*.ktx2"):
        dst_ktx = ktx.replace(".dfl.tmp", ".dfl")
        os.replace(ktx, dst_ktx)
    return map_name, "baked", f"lights={lights} peak={peak_lm:.2f}"


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--game", choices=["ef2", "ef1", "all"], default="all")
    ap.add_argument("--asset-game", choices=["ef2", "ef1", ""], default="")
    ap.add_argument("--preset", choices=["draft", "final"], default="draft")
    ap.add_argument("--threads", type=int, default=12)
    ap.add_argument("--maps", default="", help="Optional comma-separated subset of map names")
    ap.add_argument("--force", action="store_true")
    args = ap.parse_args()

    games = ["ef2", "ef1"] if args.game == "all" else [args.game]
    subset = {x.strip().lower() for x in args.maps.split(",") if x.strip()} if args.maps else None

    t0 = time.time()
    grand_baked = grand_kept = grand_fail = 0
    for game in games:
        lvl_dir = os.path.join(DATA_ROOT, game, "level")
        dfws = sorted(glob.glob(os.path.join(lvl_dir, "**", "*.dfw"), recursive=True))
        if subset:
            dfws = [p for p in dfws if os.path.splitext(os.path.relpath(p, lvl_dir))[0].lower() in subset]
        baked = kept = fail = 0
        for dfw in dfws:
            name, st, info = bake_one(game, args.asset_game or game, dfw, args.preset, args.threads, args.force)
            if st == "baked":
                baked += 1
            elif st == "keep_retail":
                kept += 1
            else:
                fail += 1
                print(f"  FAIL {game}/{name}: {info}")
        grand_baked += baked
        grand_kept += kept
        grand_fail += fail
        print(f"ef_batch_bake [{game}]: baked={baked} keep_retail={kept} fail={fail} total={len(dfws)}")

    print(f"LGT-01 batch bake complete in {time.time() - t0:.1f}s: baked={grand_baked} keep_retail={grand_kept} fail={grand_fail}")
    return 0 if grand_fail == 0 else 1


if __name__ == "__main__":
    sys.exit(main())
