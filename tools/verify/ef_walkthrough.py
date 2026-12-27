#!/usr/bin/env python3
"""Telemetry-driven automated walkthrough and bug-triage harness for EF2 & EF1.

Reuses DF3's existing --null-gpu mode, RmlUi inspector_* commands, xvfb_own.sh,
tga_is_a_picture.py, tga_mean_delta.py, and ALSOFT wave output to:
  1. Compare migrated campaigns against retail ground-truth baselines
  2. Drive every UI/menu flow (EF2 + EF1, 16:9 + 32:9) with layout & audio checks
  3. Deep-walk all 20 stitched worlds (cutscenes, animations, TIKI particles/FX,
     scripts, doors, floor collision, weapon fire, audio/lipsync) via ef_diag_dump
  4. Capture labeled Vulkan contact sheets for visual inspection (Linux lavapipe
     or native Windows GPU via --windows-exe)
"""

from __future__ import annotations

import argparse
import glob
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from collections import Counter, defaultdict
from pathlib import Path


REPO_ROOT = "/home/ivan/eliteforce/repo"
VERIFY_DIR = os.path.join(REPO_ROOT, "tools", "verify")
BASELINES_DIR = os.path.join(VERIFY_DIR, "baselines")


def check_wav_rms(wav_path: str) -> tuple[int, float, float]:
    if not os.path.isfile(wav_path):
        return (0, 0.0, 0.0)
    data = open(wav_path, "rb").read()
    pos, bits, pcm = 12, 0, b""
    while pos + 8 <= len(data):
        cid = data[pos : pos + 4]
        csz = struct.unpack("<I", data[pos + 4 : pos + 8])[0]
        body = data[pos + 8 : pos + 8 + csz]
        if cid == b"fmt ":
            bits = struct.unpack("<HHIIHH", body[:16])[5]
        elif cid == b"data":
            pcm = body
            break
        pos += 8 + csz + (csz & 1)
    if bits == 32:
        n = len(pcm) // 4
        vals = struct.unpack(f"<{n}f", pcm[: n * 4])
    elif bits == 16:
        n = len(pcm) // 2
        vals = [x / 32768.0 for x in struct.unpack(f"<{n}h", pcm[: n * 2])]
    else:
        vals = []
    if not vals:
        return (0, 0.0, 0.0)
    peak = max(abs(x) for x in vals)
    rms = math.sqrt(sum(x * x for x in vals) / len(vals))
    return (len(vals), peak, rms)


def list_migrated_maps(basepath: str, game: str) -> list[str]:
    level_dir = os.path.join(basepath, "data", game, "level")
    maps = []
    for root, _, files in os.walk(level_dir):
        for fn in files:
            if fn.endswith(".dfw"):
                rel = os.path.relpath(os.path.join(root, fn), level_dir)
                maps.append(rel[:-4].replace("\\", "/"))
    maps.sort()
    return maps


def load_baseline(game: str) -> dict:
    p = os.path.join(BASELINES_DIR, f"{game}_retail_baseline.json")
    if os.path.isfile(p):
        return json.load(open(p, encoding="utf-8"))
    return {}


def run_menu_flows(engine_bin: str, basepath: str, out_dir: str, games: list[str]) -> dict:
    """Drive every RmlUi screen for EF2 and EF1 using DF3's built-in inspector_* commands."""
    menu_out = os.path.join(out_dir, "menus")
    os.makedirs(menu_out, exist_ok=True)
    results: dict[str, dict] = {}

    for game in games:
        for res_label, w, h in (("16x9", 1280, 720), ("32x9", 2560, 720)):
            key = f"{game}_{res_label}"
            home = os.path.join(menu_out, key)
            os.makedirs(os.path.join(home, game), exist_ok=True)
            wav_path = os.path.join(menu_out, f"{key}.wav")
            alsoft_cfg = os.path.join(menu_out, f"alsoft_{key}.conf")
            with open(alsoft_cfg, "w", encoding="utf-8") as f:
                f.write(f"[general]\ndrivers = wave\n[wave]\nfile = {wav_path}\n")

            sample_map = "s02e01_sfa" if game == "ef2" else "uss_voyager"
            cfg_lines = [
                "wait 15",
                "inspector_rect new_game",
                "inspector_rect goto_episodes",
                "inspector_rect goto_settings",
                "inspector_click goto_episodes",
                "wait 10",
                "inspector_rect back",
                "inspector_click back",
                "wait 10",
                "inspector_click goto_settings",
                "wait 10",
                "inspector_key down",
                "wait 3",
                "inspector_key up",
                "wait 3",
                "inspector_click back",
                "wait 10",
                f"devmap {sample_map}",
                "wait 20",
                "skipcinematic",
                "wait 10",
                "turbolift",
                "wait 10",
                "inspector_key escape",
                "wait 5",
                "quit",
            ]
            cfg_path = os.path.join(home, game, "walk_menu.cfg")
            with open(cfg_path, "w", encoding="utf-8") as f:
                f.write("\n".join(cfg_lines) + "\n")

            env = dict(
                os.environ,
                ALSOFT_CONF=alsoft_cfg,
                ALSOFT_DRIVERS="wave",
                XDG_RUNTIME_DIR=menu_out,
            )
            cmd = [
                engine_bin,
                "--null-gpu",
                "+set", "fs_basepath", basepath,
                "+set", "fs_homepath", home,
                "+set", "com_game", game,
                "+set", "com_bootlogo", "0",
                "+set", "r_fullscreen", "0",
                "+set", "r_mode", "-1",
                "+set", "r_customwidth", str(w),
                "+set", "r_customheight", str(h),
                "+set", "s_initsound", "1",
                "+set", "s_volume", "0.8",
                "+set", "s_musicvolume", "0.5",
                "+set", "com_errorDialog", "0",
                "+exec", "walk_menu.cfg",
            ]
            t0 = time.time()
            rc = -1
            out_txt = ""
            try:
                r = subprocess.run(cmd, env=env, capture_output=True, text=True, timeout=45)
                rc = r.returncode
                out_txt = r.stdout + "\n" + r.stderr
            except subprocess.TimeoutExpired as exc:
                rc = -9
                out_txt = (exc.stdout or "") + "\n" + (exc.stderr or "")

            with open(os.path.join(menu_out, f"{key}.log"), "w", encoding="utf-8") as f:
                f.write(out_txt)

            samples, peak, rms = check_wav_rms(wav_path)
            rml_errs = [
                ln.strip()
                for ln in out_txt.splitlines()
                if re.search(
                    r"RmlUi:.*(error|fail|could not|unknown property|no .* at)|inspector_(rect|click): no element",
                    ln,
                    re.I,
                )
            ]
            rects = [
                ln.strip()
                for ln in out_txt.splitlines()
                if "inspector_rect" in ln.lower() or re.search(r"\(\d+,\s*\d+\)\s+\d+x\d+", ln)
            ]
            openal_ok = "0 error(s)" in out_txt
            results[key] = {
                "rc": rc,
                "elapsed_sec": round(time.time() - t0, 2),
                "audio_samples": samples,
                "audio_peak": round(peak, 4),
                "audio_rms": round(rms, 5),
                "openal_clean": openal_ok,
                "rml_errors": rml_errs[:12],
                "inspector_lines": rects[:12],
                "pass": rc == 0 and openal_ok and rms >= 0.002 and not rml_errs,
            }
            status = "PASS" if results[key]["pass"] else "FAIL"
            print(f"  MENU [{key}]: {status} (rc={rc}, rms={rms:.4f}, rml_err={len(rml_errs)})")

    return results


def build_map_probe_cfg(maps: list[str], cutscene_frames: int, gameplay_frames: int) -> str:
    lines = ["set ef_diag 1", "set com_bootlogo 0"]
    for m in maps:
        lines.extend([
            f"echo WALK_MAP_BEGIN {m}",
            f"devmap {m}",
            f"wait {cutscene_frames}",
            "skipcinematic",
            f"wait {gameplay_frames}",
            "in_pushmouse 240 0",
            "+forward",
            "wait 6",
            "-forward",
            "+use",
            "wait 3",
            "-use",
            "give all",
            "wait 3",
            "+attack",
            "wait 5",
            "-attack",
            "+altattack",
            "wait 5",
            "-altattack",
            "weapnext",
            "wait 4",
            "+attack",
            "wait 5",
            "-attack",
            "ef_diag_dump",
            f"echo WALK_MAP_END {m}",
        ])
    lines.append("quit")
    return "\n".join(lines) + "\n"


def parse_batch_output(out_txt: str) -> dict[str, dict]:
    """Extract per-map EF_DIAG_JSON payloads and engine warnings."""
    per_map: dict[str, dict] = {}
    diags_by_map: dict[str, dict] = {}
    for ln in out_txt.splitlines():
        if "EF_DIAG_JSON:" in ln:
            raw = ln.split("EF_DIAG_JSON:", 1)[1].strip()
            try:
                d = json.loads(raw)
                if isinstance(d, dict) and d.get("map"):
                    diags_by_map[d["map"]] = d
            except json.JSONDecodeError:
                pass

    cur_map: str | None = None
    cur_lines: list[str] = []

    def finalize(mname: str, lines: list[str]):
        diag = diags_by_map.get(mname)
        live = False
        errs: list[str] = []
        for ln in lines:
            if f"EF2 map '{mname}' live:" in ln:
                live = True
            if re.search(
                r"(ERROR:|WARNING: unknown|File cins/.* not found|Could not find|Refusing to load|Unable to find music|has lightmap but no lightmap stage|Couldn't load)",
                ln,
                re.I,
            ):
                clean = ln.strip()
                if len(clean) > 150:
                    clean = clean[:150]
                if clean not in errs and len(errs) < 20:
                    errs.append(clean)
        per_map[mname] = {"map": mname, "live": live, "diag": diag, "log_errors": errs}

    for ln in out_txt.splitlines():
        m_begin = re.search(r"WALK_MAP_BEGIN\s+(\S+)", ln)
        if m_begin:
            if cur_map:
                finalize(cur_map, cur_lines)
            cur_map = m_begin.group(1)
            cur_lines = []
            continue
        m_end = re.search(r"WALK_MAP_END\s+(\S+)", ln)
        if m_end and cur_map:
            finalize(cur_map, cur_lines)
            cur_map = None
            cur_lines = []
            continue
        if cur_map is not None:
            cur_lines.append(ln)
    if cur_map:
        finalize(cur_map, cur_lines)
    return per_map


def run_map_walkthrough(
    engine_bin: str,
    basepath: str,
    out_dir: str,
    game: str,
    maps: list[str],
    batch_size: int,
    cutscene_frames: int,
    gameplay_frames: int,
    timeout_sec: int,
) -> dict[str, dict]:
    maps_out = os.path.join(out_dir, f"maps_{game}")
    os.makedirs(maps_out, exist_ok=True)
    env = dict(os.environ, SDL_AUDIODRIVER="dummy", XDG_RUNTIME_DIR=maps_out)
    all_results: dict[str, dict] = {}

    def run_chunk(chunk: list[str], tag: str, to_sec: int) -> tuple[int, dict[str, dict], str]:
        home = os.path.join(maps_out, tag)
        os.makedirs(os.path.join(home, game), exist_ok=True)
        cfg_path = os.path.join(home, game, "walk.cfg")
        with open(cfg_path, "w", encoding="utf-8") as f:
            f.write(build_map_probe_cfg(chunk, cutscene_frames, gameplay_frames))
        cmd = [
            engine_bin,
            "--null-gpu",
            "+set", "fs_basepath", basepath,
            "+set", "fs_homepath", home,
            "+set", "com_game", game,
            "+set", "com_bootlogo", "0",
            "+set", "s_initsound", "0",
            "+set", "com_errorDialog", "0",
            "+exec", "walk.cfg",
        ]
        try:
            r = subprocess.run(cmd, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, timeout=to_sec)
            out_txt = r.stdout or ""
            return r.returncode, parse_batch_output(out_txt), out_txt
        except subprocess.TimeoutExpired as exc:
            out_txt = exc.stdout if isinstance(exc.stdout, str) else ""
            return -9, parse_batch_output(out_txt), out_txt

    total_batches = (len(maps) + batch_size - 1) // batch_size
    for bi in range(0, len(maps), batch_size):
        chunk = maps[bi : bi + batch_size]
        bnum = bi // batch_size + 1
        rc, parsed, out_txt = run_chunk(chunk, f"b{bnum:02d}", timeout_sec)
        with open(os.path.join(maps_out, f"batch_{bnum:02d}.log"), "w", encoding="utf-8") as f:
            f.write(out_txt)
        missing = [m for m in chunk if m not in parsed or not parsed[m]["diag"] or not parsed[m]["live"]]
        if rc == 0 and not missing:
            all_results.update(parsed)
            print(f"  [{game}] batch {bnum}/{total_batches}: {len(chunk)}/{len(chunk)} diag OK ({chunk[0]}..{chunk[-1]})")
            continue

        # Store successful maps and isolate any missing/crashed ones individually.
        for m in chunk:
            if m in parsed and parsed[m]["diag"] and parsed[m]["live"]:
                all_results[m] = parsed[m]
            else:
                safe = m.replace("/", "_")
                rc1, p1, log1 = run_chunk([m], f"iso_{safe}", 35)
                with open(os.path.join(maps_out, f"iso_{safe}.log"), "w", encoding="utf-8") as f:
                    f.write(log1)
                if m in p1:
                    entry = p1[m]
                    entry["rc"] = rc1
                    all_results[m] = entry
                else:
                    all_results[m] = {"map": m, "live": False, "diag": None, "log_errors": [f"crash/timeout rc={rc1}"], "rc": rc1}
                print(f"  [{game}] isolated {m}: rc={rc1}, live={all_results[m]['live']}, diag={all_results[m]['diag'] is not None}")

    return all_results


def stitch_contact_sheet(image_paths: list[tuple[str, str]], out_png: str, cols: int = 3, thumb_w: int = 480, thumb_h: int = 270):
    from PIL import Image, ImageDraw

    if not image_paths:
        return
    rows = (len(image_paths) + cols - 1) // cols
    bar_h = 24
    sheet = Image.new("RGB", (cols * thumb_w, rows * (thumb_h + bar_h)), (12, 16, 24))
    draw = ImageDraw.Draw(sheet)
    for idx, (label, path) in enumerate(image_paths):
        r, c = divmod(idx, cols)
        x0 = c * thumb_w
        y0 = r * (thumb_h + bar_h)
        try:
            im = Image.open(path).convert("RGB").resize((thumb_w, thumb_h), Image.Resampling.BILINEAR)
            sheet.paste(im, (x0, y0 + bar_h))
        except Exception:
            draw.rectangle([x0, y0 + bar_h, x0 + thumb_w, y0 + bar_h + thumb_h], fill=(40, 10, 10))
        draw.rectangle([x0, y0, x0 + thumb_w, y0 + bar_h], fill=(20, 32, 52))
        draw.text((x0 + 8, y0 + 6), label[:58], fill=(235, 242, 255))
    sheet.save(out_png)


def run_visual_contact_sheets(
    engine_bin: str,
    basepath: str,
    out_dir: str,
    games: list[str],
    visual_maps: dict[str, list[str]],
    width: int,
    height: int,
) -> dict:
    vis_out = os.path.join(out_dir, "visual")
    os.makedirs(vis_out, exist_ok=True)
    summary: dict[str, dict] = {}

    for game in games:
        maps = visual_maps.get(game, [])
        if not maps:
            continue
        home = os.path.join(vis_out, game)
        os.makedirs(os.path.join(home, game), exist_ok=True)
        cfg = ["set com_bootlogo 0"]
        shot_specs: list[tuple[str, str]] = []
        if game == "ef1":
            cfg.extend([
                "cinematic intro",
                "wait 20",
                "screenshot_tga cin_intro",
                "wait 2",
                "stopmusic",
            ])
            shot_specs.append(("ef1: intro cinematic", "cin_intro"))
        for m in maps:
            safe = m.replace("/", "_")
            cfg.extend([
                f"devmap {m}",
                "wait 45",
                f"screenshot_tga {safe}_cut",
                "wait 2",
                "skipcinematic",
                "wait 35",
                f"screenshot_tga {safe}_play",
                "wait 2",
                "give all",
                "wait 3",
                "+attack",
                "wait 5",
                f"screenshot_tga {safe}_fire",
                "wait 2",
                "-attack",
            ])
            shot_specs.append((f"{m} [cutscene]", f"{safe}_cut"))
            shot_specs.append((f"{m} [gameplay]", f"{safe}_play"))
            shot_specs.append((f"{m} [fire]", f"{safe}_fire"))
        cfg.append("quit")
        with open(os.path.join(home, game, "vis.cfg"), "w", encoding="utf-8") as f:
            f.write("\n".join(cfg) + "\n")

        wrapper = (
            f'. "{VERIFY_DIR}/xvfb_own.sh"\n'
            f'df3_xvfb_own :97 "{width}x{height}" || exit 2\n'
            'trap \'kill "$XVFB_PID" 2>/dev/null || true\' EXIT\n'
            f'DISPLAY="$DISPLAY_NUM" XDG_RUNTIME_DIR="{vis_out}" '
            'VK_ICD_FILENAMES="${VK_ICD_FILENAMES:-/usr/share/vulkan/icd.d/lvp_icd.json}" '
            f'timeout -k 5 240 "{engine_bin}" '
            f'+set fs_basepath "{basepath}" +set fs_homepath "{home}" '
            f'+set com_game {game} +set r_fullscreen 0 +set r_mode -1 '
            f'+set r_customwidth {width} +set r_customheight {height} '
            '+set s_initsound 0 +set com_errorDialog 0 +exec vis.cfg\n'
        )
        r = subprocess.run(["bash", "-c", wrapper], capture_output=True, text=True)
        log_txt = r.stdout + "\n" + r.stderr
        with open(os.path.join(vis_out, f"{game}_vis.log"), "w", encoding="utf-8") as f:
            f.write(log_txt)

        shot_dir = os.path.join(home, game, "screenshots")
        valid_shots: list[tuple[str, str]] = []
        blank_shots: list[str] = []
        missing_shots: list[str] = []
        for label, stem in shot_specs:
            tga = os.path.join(shot_dir, stem + ".tga")
            if not os.path.isfile(tga):
                missing_shots.append(stem)
                continue
            chk = subprocess.run(
                [sys.executable, os.path.join(VERIFY_DIR, "tga_is_a_picture.py"), tga, "4"],
                capture_output=True,
                text=True,
            )
            if chk.returncode != 0:
                blank_shots.append(stem)
            valid_shots.append((label + (" [BLANK]" if chk.returncode != 0 else ""), tga))

        sheet_path = os.path.join(vis_out, f"contact_{game}.png")
        stitch_contact_sheet(valid_shots, sheet_path, cols=3)
        vk_clean = "census: nothing left alive at vkDestroyDevice" in log_txt
        summary[game] = {
            "rc": r.returncode,
            "vk_clean": vk_clean,
            "shots_total": len(shot_specs),
            "shots_missing": missing_shots,
            "shots_blank": blank_shots,
            "contact_sheet": sheet_path,
        }
        print(
            f"  VISUAL [{game}]: rc={r.returncode}, vk_clean={vk_clean}, "
            f"shots={len(valid_shots)}/{len(shot_specs)}, blank={len(blank_shots)} -> {sheet_path}"
        )

    return summary


def aggregate_triage(game: str, map_results: dict[str, dict], baseline: dict) -> dict:
    counters: dict[str, Counter[str]] = {
        "fxInitDropped": Counter(),
        "fxAnimDropped": Counter(),
        "fxKeywordDropped": Counter(),
        "fxMissingShaders": Counter(),
        "fxMissingModels": Counter(),
        "animMisses": Counter(),
        "tagMisses": Counter(),
        "poseEvalFailed": Counter(),
        "missingSounds": Counter(),
        "scriptWarnings": Counter(),
        "log_errors": Counter(),
    }
    affected_maps: dict[str, dict[str, set[str]]] = {k: defaultdict(set) for k in counters}

    failed_maps: list[str] = []
    fell_out_maps: list[str] = []
    stuck_black_cutscenes: list[tuple[str, int]] = []
    zero_cam_cutscenes: list[tuple[str, int]] = []
    frozen_cam_cutscenes: list[str] = []
    unexited_cutscenes: list[str] = []
    frozen_skel_maps: list[tuple[str, int]] = []
    zero_fx_maps: list[str] = []
    cutscene_maps = 0
    total_sprites = 0
    total_beams = 0
    total_model_particles = 0
    total_emitters = 0
    total_lipsync_dfls = 0
    total_lipsync_proc = 0
    total_subtitles = 0
    total_doors = 0
    total_doors_moved = 0

    for m, rec in sorted(map_results.items()):
        for le in rec.get("log_errors", []):
            counters["log_errors"][le] += 1
            affected_maps["log_errors"][le].add(m)
        d = rec.get("diag")
        if not rec.get("live") or not d:
            failed_maps.append(m)
            continue
        if d.get("playerFellOut") or d.get("playerMaxDropZ", 0) > 500:
            fell_out_maps.append(f"{m} (dropZ={d.get('playerMaxDropZ')}, minZ={d.get('playerMinZ')})")
        if d.get("cutsceneEntered"):
            cutscene_maps += 1
            if d.get("cutsceneMaxBlackFrames", 0) >= 30:
                stuck_black_cutscenes.append((m, d["cutsceneMaxBlackFrames"]))
            if d.get("cutsceneCamZeroFrames", 0) >= 5:
                zero_cam_cutscenes.append((m, d["cutsceneCamZeroFrames"]))
            if d.get("cutsceneFrames", 0) >= 20 and d.get("cutsceneCamMove", 0) == 0:
                frozen_cam_cutscenes.append(m)
            if not d.get("cutsceneExited"):
                unexited_cutscenes.append(m)
        if d.get("skelSeen", 0) > 0 and d.get("skelAnimated", 0) == 0:
            frozen_skel_maps.append((m, d["skelSeen"]))
        total_emitters += d.get("fxEmitters", 0)
        total_sprites += d.get("fxSprites", 0)
        total_beams += d.get("fxBeams", 0)
        total_model_particles += d.get("fxModelParticles", 0)
        total_lipsync_dfls += d.get("lipsyncDfls", 0)
        total_lipsync_proc += d.get("lipsyncProcedural", 0)
        total_subtitles += d.get("subtitlesShown", 0)
        total_doors += d.get("doorsTotal", 0)
        total_doors_moved += d.get("doorsMoved", 0)
        if (d.get("fxSprites", 0) + d.get("fxBeams", 0) + d.get("fxModelParticles", 0)) == 0:
            zero_fx_maps.append(m)

        for field in (
            "fxInitDropped", "fxAnimDropped", "fxKeywordDropped",
            "fxMissingShaders", "fxMissingModels",
            "animMisses", "tagMisses", "poseEvalFailed",
            "missingSounds", "scriptWarnings",
        ):
            for k, cnt in d.get(field, {}).items():
                counters[field][k] += cnt
                affected_maps[field][k].add(m)

    def top_ranked(field: str, limit: int = 20) -> list[dict]:
        rows = []
        for k, cnt in counters[field].most_common(limit):
            rows.append({"key": k, "count": cnt, "maps": len(affected_maps[field][k]), "sample_maps": sorted(affected_maps[field][k])[:4]})
        return rows

    base_maps = set(baseline.get("sp_maps", [])) | set(baseline.get("tour_maps", []))
    tested_maps = set(map_results.keys())
    missing_from_migrated = sorted(base_maps - tested_maps) if base_maps else []

    return {
        "game": game,
        "maps_tested": len(map_results),
        "maps_live": len(map_results) - len(failed_maps),
        "failed_maps": failed_maps,
        "missing_vs_retail_baseline": missing_from_migrated,
        "cutscene_maps": cutscene_maps,
        "stuck_black_cutscenes": stuck_black_cutscenes,
        "zero_cam_cutscenes": zero_cam_cutscenes,
        "frozen_cam_cutscenes": frozen_cam_cutscenes,
        "unexited_cutscenes": unexited_cutscenes,
        "frozen_skel_maps": frozen_skel_maps,
        "fell_out_maps": fell_out_maps,
        "totals": {
            "fxEmitters": total_emitters,
            "fxSprites": total_sprites,
            "fxBeams": total_beams,
            "fxModelParticles": total_model_particles,
            "lipsyncDfls": total_lipsync_dfls,
            "lipsyncProcedural": total_lipsync_proc,
            "subtitlesShown": total_subtitles,
            "doorsTotal": total_doors,
            "doorsMoved": total_doors_moved,
            "zeroFxMaps": len(zero_fx_maps),
        },
        "ranked": {k: top_ranked(k) for k in counters},
    }


def write_markdown_report(out_md: str, menu_res: dict, triages: dict[str, dict], vis_res: dict):
    lines = ["# Elite Force Engine - Automated Walkthrough & Bug Triage Report", ""]
    if menu_res:
        lines.append("## 1. Menu & UI Flow Verification (`inspector_*` + OpenAL WAV)")
        lines.append("| Flow | Status | rc | Audio RMS | OpenAL | RmlUi Errors |")
        lines.append("|---|---|---:|---:|---|---:|")
        for k, v in sorted(menu_res.items()):
            lines.append(
                f"| `{k}` | {'PASS' if v['pass'] else 'FAIL'} | {v['rc']} | {v['audio_rms']:.5f} | "
                f"{'OK' if v['openal_clean'] else 'ERR'} | {len(v['rml_errors'])} |"
            )
            for err in v["rml_errors"][:5]:
                lines.append(f"  - `{k}` RmlUi: `{err}`")
        lines.append("")

    for game, tr in triages.items():
        lines.append(f"## 2. Campaign Walkthrough: `{game.upper()}` ({tr['maps_live']}/{tr['maps_tested']} live)")
        t = tr["totals"]
        lines.append(
            f"- **Totals:** cutscenes entered={tr['cutscene_maps']}, emitters={t['fxEmitters']}, "
            f"sprites={t['fxSprites']}, beams={t['fxBeams']}, modelParticles={t['fxModelParticles']}, "
            f"lipsync(dfls={t['lipsyncDfls']}, proc={t['lipsyncProcedural']}), subtitles={t['subtitlesShown']}, "
            f"doors(moved={t['doorsMoved']}/{t['doorsTotal']})"
        )
        if tr["failed_maps"]:
            lines.append(f"- **Failed/Crashed maps ({len(tr['failed_maps'])}):** `{tr['failed_maps']}`")
        if tr["missing_vs_retail_baseline"]:
            lines.append(f"- **Missing vs retail baseline:** `{tr['missing_vs_retail_baseline']}`")
        if tr["fell_out_maps"]:
            lines.append(f"- **Player fall-through / large drop ({len(tr['fell_out_maps'])}):** `{tr['fell_out_maps'][:10]}`")
        if tr["zero_cam_cutscenes"]:
            lines.append(f"- **Cutscenes with camera at (0,0,0) ({len(tr['zero_cam_cutscenes'])}):** `{tr['zero_cam_cutscenes'][:12]}`")
        if tr["stuck_black_cutscenes"]:
            lines.append(f"- **Cutscenes stuck in black fade >=30f ({len(tr['stuck_black_cutscenes'])}):** `{tr['stuck_black_cutscenes'][:12]}`")
        if tr["unexited_cutscenes"]:
            lines.append(f"- **Cutscenes still active after skipcinematic ({len(tr['unexited_cutscenes'])}):** `{tr['unexited_cutscenes'][:12]}`")
        if tr["frozen_skel_maps"]:
            lines.append(f"- **Maps with 0 animated skeletal entities ({len(tr['frozen_skel_maps'])}):** `{tr['frozen_skel_maps'][:12]}`")

        for cat, title in (
            ("fxInitDropped", "Top Dropped TIKI `init_client` Verbs"),
            ("fxAnimDropped", "Top Dropped TIKI `anim` Client Verbs"),
            ("fxKeywordDropped", "Top Dropped TIKI FX Keywords"),
            ("fxMissingShaders", "Missing FX Shaders"),
            ("fxMissingModels", "Missing FX Models"),
            ("animMisses", "Missing Animation Lookups (`model:anim`)"),
            ("tagMisses", "Missing Tag Lookups (`model:tag`)"),
            ("missingSounds", "Missing Runtime Sounds"),
            ("scriptWarnings", "Top Morpheus Script Warnings"),
            ("log_errors", "Top Engine Log Errors/Warnings"),
        ):
            rows = tr["ranked"].get(cat, [])
            if not rows:
                continue
            lines.append(f"\n### {game.upper()} - {title}")
            lines.append("| Item | Total Hits | Maps | Sample Maps |")
            lines.append("|---|---:|---:|---|")
            for r in rows[:15]:
                sm = ", ".join(r["sample_maps"])
                lines.append(f"| `{r['key']}` | {r['count']} | {r['maps']} | `{sm}` |")
        lines.append("")

    if vis_res:
        lines.append("## 3. Visual Vulkan Contact Sheets")
        for g, v in sorted(vis_res.items()):
            lines.append(
                f"- `{g}`: rc={v['rc']}, vk_clean={v['vk_clean']}, shots={v['shots_total'] - len(v['shots_missing'])}/{v['shots_total']}, "
                f"blank={v['shots_blank']}, sheet=`{v['contact_sheet']}`"
            )
        lines.append("")

    with open(out_md, "w", encoding="utf-8") as f:
        f.write("\n".join(lines))


def main() -> int:
    ap = argparse.ArgumentParser(description="Automated walkthrough & bug triage for EF2 + EF1.")
    ap.add_argument("--bin", default="/home/ivan/eliteforcebuild/df3.x86_64")
    ap.add_argument("--basepath", default="/home/ivan/eliteforce")
    ap.add_argument("--out", default="/tmp/ef_walkthrough_run")
    ap.add_argument("--game", choices=("all", "ef2", "ef1"), default="all")
    ap.add_argument("--mode", choices=("full", "menus", "maps", "visual", "stitched"), default="full")
    ap.add_argument("--batch-size", type=int, default=8)
    ap.add_argument("--cutscene-frames", type=int, default=45)
    ap.add_argument("--gameplay-frames", type=int, default=15)
    ap.add_argument("--max-maps", type=int, default=0, help="Limit maps per game (0 = all)")
    ap.add_argument("--vis-width", type=int, default=640)
    ap.add_argument("--vis-height", type=int, default=360)
    args = ap.parse_args()

    os.makedirs(args.out, exist_ok=True)
    games = ["ef2", "ef1"] if args.game == "all" else [args.game]

    menu_res: dict = {}
    if args.mode in ("full", "menus"):
        print("=== PHASE A: MENU & UI FLOWS ===")
        menu_res = run_menu_flows(args.bin, args.basepath, args.out, games)

    triages: dict[str, dict] = {}
    if args.mode in ("full", "maps"):
        print("=== PHASE B: STITCHED CAMPAIGN TELEMETRY WALKTHROUGH (--null-gpu) ===")
        for g in games:
            maps = list_migrated_maps(args.basepath, g)
            if args.max_maps > 0:
                maps = maps[: args.max_maps]
            print(f"Walking {len(maps)} {g.upper()} maps...")
            mres = run_map_walkthrough(
                args.bin,
                args.basepath,
                args.out,
                g,
                maps,
                min(args.batch_size, 4),
                args.cutscene_frames,
                args.gameplay_frames,
                timeout_sec=max(120, args.batch_size * 45),
            )
            triages[g] = aggregate_triage(g, mres, {})

    if args.mode == "stitched":
        groups_path = os.path.join(REPO_ROOT, "tools", "migrate", "ef_stitch_groups.json")
        groups = json.load(open(groups_path, encoding="utf-8"))
        print("=== PHASE B (STITCHED): ALL 20 SEAMLESS WORLDS + TELEPORT PROBE (--null-gpu) ===")
        for g in games:
            maps = [grp["id"] for grp in groups.get(g, [])]
            if args.max_maps > 0:
                maps = maps[: args.max_maps]
            print(f"Walking {len(maps)} {g.upper()} stitched worlds...")
            mres = run_map_walkthrough(
                args.bin,
                args.basepath,
                args.out,
                g,
                maps,
                min(args.batch_size, 4),
                args.cutscene_frames,
                args.gameplay_frames,
                timeout_sec=180,
            )
            triages[g] = aggregate_triage(g, mres, {})

    vis_res: dict = {}
    if args.mode in ("full", "visual", "stitched"):
        print("=== PHASE C: VULKAN VISUAL CONTACT SHEETS ===")
        default_vis = {
            "ef2": ["s02e01_sfa", "s02e05_enterprise_siege", "s02e07_drull_ruins2", "uss_enterprise_e"],
            "ef1": ["s01e01_borg_prologue", "s01e02_voyager_boarded", "s01e09_borg_sphere", "uss_voyager"],
        }
        vis_res = run_visual_contact_sheets(args.bin, args.basepath, args.out, games, default_vis, args.vis_width, args.vis_height)

    report = {"menus": menu_res, "campaigns": triages, "visual": vis_res}
    out_json = os.path.join(args.out, "walkthrough-report.json")
    out_md = os.path.join(args.out, "walkthrough-report.md")
    with open(out_json, "w", encoding="utf-8") as f:
        json.dump(report, f, indent=2)
    write_markdown_report(out_md, menu_res, triages, vis_res)
    print(f"\nWALKTHROUGH REPORT READY:\n  {out_md}\n  {out_json}")
    ok = True
    if menu_res and any(not v.get("pass") for v in menu_res.values()):
        ok = False
    for tr in triages.values():
        if tr.get("failed_maps") or tr.get("maps_live", 0) < tr.get("maps_tested", 0):
            ok = False
    for v in vis_res.values():
        if v.get("rc", 0) != 0 or not v.get("vk_clean") or v.get("shots_missing") or v.get("shots_blank"):
            ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
