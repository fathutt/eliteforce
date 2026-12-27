#!/usr/bin/env python3
"""GEO-02: End-to-end Blender 5.2 seamless location stitcher for all 20 EF1+EF2 worlds.

For each world in tools/migrate/ef_stitch_groups.json:
  1. df3migrate stitch --skip-compile -> data/<game>/level/src/<world>/
     (level.src, entities.src, scene.glb, collision.src, stitch_manifest.json)
  2. Blender 5.2 headless (tools/blender_bridge.py clean-uv) -> clean welded mesh + UV1
  3. df3convert level -> data/<game>/level/<world>.dfw + <world>.dfnav
  4. df3convert floorplan -> data/<game>/level/<world>.dfmap
  5. Merge DF3 runtime scripts/dialogs/music/precache:
     maps/<world>.dfscript (Part 0 script + stitch_goto_s<k> / stitch_enter_<id> threads),
     text/en/dialog_<world>.def, music/<world>.dfscript, precache/<world>.dfscript
  6. Optional df3bake HDR lightmap + directional deluxe + lightgrid + IBL .ktx2
"""

import argparse
from concurrent.futures import ThreadPoolExecutor, as_completed
import json
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

REPO_ROOT = Path("/home/ivan/eliteforce/repo")
BUILD_DIR = Path("/home/ivan/eliteforcebuild")
DATA_ROOT = Path("/home/ivan/eliteforce/data")
RETAIL_EF1 = Path("/mnt/f/eliteforce/retail/ef1/BaseEF")
RETAIL_EF2 = Path("/mnt/f/eliteforce/retail/ef2/base")
GROUPS_JSON = REPO_ROOT / "tools/migrate/ef_stitch_groups.json"
BRIDGE_PY = REPO_ROOT / "tools/blender_bridge.py"
BAKE_PY = REPO_ROOT / "tools/migrate/ef_batch_bake.py"


def run_cmd(cmd: list[str], label: str) -> str:
    res = subprocess.run(cmd, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    if res.returncode != 0:
        sys.stderr.write(f"FAIL [{label}] rc={res.returncode}:\n{res.stdout[-1500:]}\n{res.stderr[-1500:]}\n")
        raise RuntimeError(f"{label} failed")
    return res.stdout


def strip_dfscript_header(text: str) -> str:
    lines = text.splitlines()
    i = 0
    while i < len(lines):
        s = lines[i].strip()
        if not s or s.startswith("@version") or s.startswith("@kind"):
            i += 1
        else:
            break
    return "\n".join(lines[i:])


def merge_world_scripts(game: str, src_game: str, world_id: str, manifest: dict):
    groot = DATA_ROOT / game
    sroot = DATA_ROOT / src_game
    parts = manifest["parts"]
    part0 = parts[0]["map"]

    # 1. maps/<world>.dfscript: Part 0 verbatim + seamless warp/entry threads for all parts.
    p0_scr = sroot / "maps" / f"{part0}.dfscript"
    base_body = ""
    if p0_scr.is_file():
        base_body = strip_dfscript_header(p0_scr.read_text(encoding="utf-8", errors="replace"))
    else:
        base_body = "void main()\n{\n    waitforplayer();\n}\n"

    # Trigger EF1 info_player_start target offline so ef2_server needs zero EF1 special-casing.
    start_target = manifest.get("startTarget", "").strip()
    if src_game == "ef1" and start_target and f'trigger( "${start_target}" )' not in base_body:
        base_body = re.sub(
            r'(wait[Ff]or[Pp]layer\s*\(\s*\)\s*;)',
            rf'\1\n\ttrigger( "${start_target}" );',
            base_body,
            count=1,
        )

    # Build Morpheus warp + section-entry helpers for every stitched part.
    helper_lines = [
        "",
        "# --- GEO-02 seamless stitched section teleporters & entry threads ---",
    ]
    for p in parts:
        idx = int(p["index"])
        cid = p["id"]
        ox, oy, oz = p["entryOrigin"]
        ang = p["entryAngle"]
        helper_lines.extend([
            f"void stitch_enter_{cid}()",
            "{",
            f"    print( \"[stitch] entered section {cid}\\n\" );",
            "}",
            "",
            f"void stitch_goto_s{idx}()",
            "{",
            f"    $player.warp( '{ox:.2f} {oy:.2f} {oz:.2f}' );",
            f"    $player.playerviewangles( '0 {ang:.1f} 0' );",
            f"    thread stitch_enter_{cid}();",
            "}",
            "",
        ])

    # Declare prototypes at top so any order works cleanly in Morpheus compiler.
    proto_lines = []
    for p in parts:
        idx = int(p["index"])
        cid = p["id"]
        proto_lines.append(f"void stitch_enter_{cid}();")
        proto_lines.append(f"void stitch_goto_s{idx}();")

    merged_scr = (
        "@version 1\n@kind script\n\n"
        f"# GEO-02 stitched world: {game}/{world_id} ({len(parts)} parts)\n"
        + "\n".join(proto_lines) + "\n\n"
        + base_body.rstrip() + "\n"
        + "\n".join(helper_lines)
    )
    out_scr = groot / "maps" / f"{world_id}.dfscript"
    out_scr.parent.mkdir(parents=True, exist_ok=True)
    out_scr.write_text(merged_scr, encoding="utf-8")

    # 2. text/en/dialog_<world>.def: merge all part dialog definitions (preserving order, dedup keys).
    seen_keys = set()
    dlg_lines = []
    for p in parts:
        pm = p["map"]
        dp = sroot / "text/en" / f"dialog_{pm}.def"
        if not dp.is_file():
            continue
        for line in dp.read_text(encoding="utf-8", errors="replace").splitlines():
            s = line.strip()
            if not s or s.startswith("//") or s.startswith("#"):
                continue
            m = re.match(r'^(\S+)\s+(.*)$', s)
            if m:
                k = m.group(1).lower()
                if k not in seen_keys:
                    seen_keys.add(k)
                    dlg_lines.append(line)
    if dlg_lines:
        out_dlg = groot / "text/en" / f"dialog_{world_id}.def"
        out_dlg.parent.mkdir(parents=True, exist_ok=True)
        out_dlg.write_text("\n".join(dlg_lines) + "\n", encoding="utf-8")

    # 3. music/<world>.dfscript: copy part 0 soundtrack if present.
    p0_mus = sroot / "music" / f"{part0}.dfscript"
    if p0_mus.is_file():
        out_mus = groot / "music" / f"{world_id}.dfscript"
        out_mus.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(p0_mus, out_mus)

    # 4. precache/<world>.dfscript: union of all parts' precache lists.
    pre_seen = set()
    pre_lines = []
    for p in parts:
        pm = p["map"]
        pp = sroot / "precache" / f"{pm}.dfscript"
        if not pp.is_file():
            continue
        body = strip_dfscript_header(pp.read_text(encoding="utf-8", errors="replace"))
        for line in body.splitlines():
            s = line.strip()
            if not s or s.startswith("#"):
                continue
            kl = s.lower()
            if kl not in pre_seen:
                pre_seen.add(kl)
                pre_lines.append(line)
    if pre_lines:
        out_pre = groot / "precache" / f"{world_id}.dfscript"
        out_pre.parent.mkdir(parents=True, exist_ok=True)
        out_pre.write_text(
            "@version 1\n@kind script\n\n" + "\n".join(pre_lines) + "\n",
            encoding="utf-8",
        )


def process_world(game: str, group: dict, args) -> dict:
    wid = group["id"]
    maps = group["maps"]
    src_game = group.get("source", game)
    is_hub = bool(group.get("hub", False))
    hub_decks = int(group.get("hubDecks", 0))
    retail = RETAIL_EF1 if src_game == "ef1" else RETAIL_EF2
    groot = DATA_ROOT / game
    src_dir = groot / "level/src" / wid
    dfw_path = groot / "level" / f"{wid}.dfw"
    nav_path = groot / "level" / f"{wid}.dfnav"
    map_path = groot / "level" / f"{wid}.dfmap"

    t0 = time.time()
    scene_glb = src_dir / "scene.glb"
    out_stitch = "skipped (--from-src)"
    if args.from_src:
        if not scene_glb.is_file() or not (src_dir / "stitch_manifest.json").is_file():
            raise RuntimeError(f"--from-src requires existing {src_dir}/scene.glb and stitch_manifest.json")
    else:
        # 1. Export stitched level/src/<world>/ + stitch_manifest.json
        stitch_cmd = [
            str(BUILD_DIR / "df3migrate"), "stitch",
            "--retail", str(retail),
            "--maps", ",".join(maps),
            "--out-name", wid,
            "--out-src", str(src_dir),
            "--skip-compile",
        ]
        if src_game == "ef1":
            stitch_cmd.append("--ef1")
        if is_hub:
            stitch_cmd.append("--hub")
            if hub_decks > 0:
                stitch_cmd.extend(["--hub-decks", str(hub_decks)])
        out_stitch = run_cmd(stitch_cmd, f"stitch {game}/{wid}")

    # 2. Blender 5.2 headless pass (mesh cleanup, seam weld, UV1 lightmap unwrap)
    if not args.skip_blender:
        blender_cmd = [
            sys.executable, str(BRIDGE_PY), "clean-uv",
            str(scene_glb), str(scene_glb),
            "--weld-distance", "0.001",
            "--uv-angle", "66.0",
            "--uv-margin", "0.02",
            "--lm-chunk-m", "55.0",
            "--skip-uv-mats", "skies/,sky/,skyportal,water_,lakewater,wfall,caulk,nodraw,clip,forcefield",
        ]
        if args.no_uv1:
            blender_cmd.append("--no-uv1")
        run_cmd(blender_cmd, f"blender {game}/{wid}")

    # 3. Compile Blender-processed level/src/<world> -> .dfw + .dfnav
    conv_cmd = [
        str(BUILD_DIR / "df3convert"), "level",
        "--in", str(src_dir),
        "--out", str(dfw_path),
        "--nav-out", str(nav_path),
    ]
    out_conv = run_cmd(conv_cmd, f"convert {game}/{wid}")

    # 4. Build 2D tactical floorplan (.dfmap)
    fp_cmd = [
        str(BUILD_DIR / "df3convert"), "floorplan",
        "--in", str(dfw_path),
        "--nav", str(nav_path),
        "--out", str(map_path),
    ]
    if nav_path.is_file():
        try:
            run_cmd(fp_cmd, f"floorplan {game}/{wid}")
        except RuntimeError:
            # Fallback to ColMesh-only floorplan if nav had 0 walkable polys
            run_cmd([str(BUILD_DIR / "df3convert"), "floorplan",
                     "--in", str(dfw_path), "--out", str(map_path)], f"floorplan-col {game}/{wid}")

    # 5. Merge runtime scripts, dialogs, music, precache (guarded by --skip-scripts to preserve M8 edits)
    if not args.skip_scripts:
        manifest = json.loads((src_dir / "stitch_manifest.json").read_text(encoding="utf-8"))
        merge_world_scripts(game, src_game, wid, manifest)

    # 6. Optional HDR lightmap + directional deluxe + lightgrid + SKY-12 IBL bake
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
        out_bake = run_cmd(bake_cmd, f"bake {game}/{wid}")
        bake_info = out_bake.strip().splitlines()[-1] if out_bake.strip() else "ok"

    dt = time.time() - t0
    print(f"  OK {game}/{wid:26s} parts={len(maps):2d} dfw={dfw_path.stat().st_size//1024:5d}KB "
          f"nav={nav_path.stat().st_size//1024 if nav_path.is_file() else 0:4d}KB "
          f"({dt:.1f}s) {bake_info}")
    return {
        "game": game,
        "id": wid,
        "parts": len(maps),
        "dfwBytes": dfw_path.stat().st_size,
        "navBytes": nav_path.stat().st_size if nav_path.is_file() else 0,
        "seconds": round(dt, 2),
        "stitch": out_stitch.strip(),
        "convert": out_conv.strip(),
    }


def main() -> int:
    ap = argparse.ArgumentParser(description="GEO-02 Blender 5.2 seamless stitch pipeline for all 20 EF1+EF2 worlds.")
    ap.add_argument("--game", choices=["ef1", "ef2", "all"], default="all")
    ap.add_argument("--worlds", default="", help="Optional comma-separated subset of world IDs")
    ap.add_argument("--preset", choices=["draft", "final"], default="draft")
    ap.add_argument("--threads", type=int, default=12)
    ap.add_argument("--jobs", type=int, default=1, help="Parallel worlds to stitch/Blender simultaneously")
    ap.add_argument("--from-src", "--skip-stitch", dest="from_src", action="store_true",
                    help="Compile/bake directly from existing level/src/<world>/ without running df3migrate stitch")
    ap.add_argument("--skip-scripts", action="store_true",
                    help="Preserve existing maps/*.dfscript, dialog, music, and precache files")
    ap.add_argument("--skip-blender", action="store_true")
    ap.add_argument("--skip-bake", action="store_true")
    ap.add_argument("--no-uv1", action="store_true")
    args = ap.parse_args()

    groups = json.loads(GROUPS_JSON.read_text(encoding="utf-8"))
    subset = {x.strip().lower() for x in args.worlds.split(",") if x.strip()} if args.worlds else None
    games = ["ef1", "ef2"] if args.game == "all" else [args.game]

    work = []
    for game in games:
        for grp in groups[game]:
            if subset and grp["id"].lower() not in subset:
                continue
            work.append((game, grp))

    t_all = time.time()
    results = []
    failed = []
    if args.jobs <= 1 or len(work) <= 1:
        for game, grp in work:
            try:
                results.append(process_world(game, grp, args))
            except Exception as exc:
                failed.append(f"{game}/{grp['id']}: {exc}")
    else:
        with ThreadPoolExecutor(max_workers=args.jobs) as ex:
            futs = {ex.submit(process_world, g, grp, args): (g, grp["id"]) for g, grp in work}
            for fut in as_completed(futs):
                g, wid = futs[fut]
                try:
                    results.append(fut.result())
                except Exception as exc:
                    failed.append(f"{g}/{wid}: {exc}")

    print(f"\nGEO-02 pipeline finished in {time.time() - t_all:.1f}s: ok={len(results)} failed={len(failed)}")
    for f in failed:
        print(f"  FAILED: {f}", file=sys.stderr)
    return 0 if not failed else 1


if __name__ == "__main__":
    sys.exit(main())
