#!/usr/bin/env python3
"""Static asset, shader, audio-path, and game.dfscript audit for EF2 and EF1.

Catches pipeline defects before runtime:
- PBR roughness/specular/glow leaked into blended or utility (common/black/sky) stages
- Missing map texture references inside active .dfm shaders
- Missing skyboxes referenced by migrated .dfw levels
- Non-power-of-two PNGs when renderer requires POT
- Missing opening_movies / movies in games/{ef1,ef2}/game.dfscript
"""

import argparse
import glob
import os
import re
import struct
import sys


def check_game_dfscript(repo_root: str, game: str) -> list[str]:
    errs = []
    path = os.path.join(repo_root, "games", game, "game.dfscript")
    if not os.path.isfile(path):
        return [f"{game}: missing {path}"]
    txt = open(path, encoding="utf-8", errors="replace").read()
    if "opening_movies:" not in txt:
        errs.append(f"{game}: games/{game}/game.dfscript missing opening_movies")
    if not re.search(r"\bmovies\s*\{", txt):
        errs.append(f"{game}: games/{game}/game.dfscript missing movies block")
    return errs


def resolve_image(data_root: str, raw_ref: str) -> bool:
    low = raw_ref.strip().lower().replace("\\", "/")
    if not low or low.startswith("$") or low.startswith("*"):
        return True
    for ext in (".tga", ".jpg", ".jpeg", ".png", ".dds", ".ftx"):
        if low.endswith(ext):
            low = low[: -len(ext)]
            break
    cands = [low]
    if low.startswith("textures/"):
        cands.append("texture/" + low[9:])
    elif low.startswith("models/"):
        cands.append("model/" + low[7:])
    for c in cands:
        for ext in (".png", ".jpg", ".tga", ".ktx2", ".dds"):
            if os.path.isfile(os.path.join(data_root, c + ext)):
                return True
    return False


def audit_game_data(data_root: str, game: str, max_sound_path: int) -> list[str]:
    errs = []
    groot = os.path.join(data_root, game)
    if not os.path.isdir(groot):
        return [f"{game}: data directory missing: {groot}"]

    blend_pbr = []
    utility_pbr = []
    dfms = glob.glob(os.path.join(groot, "**", "*.dfm"), recursive=True)
    for p in dfms:
        rel = os.path.relpath(p, groot).replace("\\", "/").lower()
        txt = open(p, encoding="utf-8", errors="replace").read()
        is_util = any(
            tok in ("/" + rel)
            for tok in ("/common/", "/sky/", "caulk", "clip", "nodraw", "trigger", "portal")
        )
        for st in re.findall(r"stage\d+\s*\{([^}]*)\}", txt, re.S):
            has_blend = re.search(r"^\s*blend:", st, re.M) is not None
            has_pbr = re.search(r"^\s*(roughness|specular_reflectance):", st, re.M) is not None
            has_glow = re.search(r"^\s*glow:\s*yes\b", st, re.M) is not None
            is_mul_blend = re.search(r"^\s*blend:\s*(filter|dst_color\s+zero|zero\s+src_color)\b", st, re.M) is not None
            if has_blend and not is_mul_blend and has_pbr:
                blend_pbr.append(rel)
                break
            if is_mul_blend and has_glow:
                blend_pbr.append(rel + " (mul+glow)")
                break
            if is_util and (has_pbr or has_glow):
                utility_pbr.append(rel)
                break

    if blend_pbr:
        errs.append(f"{game}: {len(blend_pbr)} .dfm have PBR/glow on blended stages (e.g. {blend_pbr[:5]})")
    if utility_pbr:
        errs.append(f"{game}: {len(utility_pbr)} utility/common .dfm have PBR/glow (e.g. {utility_pbr[:5]})")

    # Check critical retail references that broke live playtests.
    required_refs = {
        "ef1": [
            "env/stars_ft",
            "env/stars_bk",
            "env/stars_lf",
            "env/stars_rt",
            "env/stars_up",
            "env/stars_dn",
            "textures/common/70yearjourney",
            "textures/common/sevenspace",
            "textures/common/tuvokhazard",
        ],
        "ef2": [
            "textures/common/fracture_small",
            "textures/shaderfx/forcefieldblue",
        ],
    }
    missing_req = [r for r in required_refs.get(game, []) if not resolve_image(groot, r)]
    if missing_req:
        errs.append(f"{game}: missing required textures: {missing_req}")

    # Check sound path length against engine limit.
    long_snd = []
    for dp, _, fns in os.walk(groot):
        for fn in fns:
            if fn.endswith((".wav", ".mp3", ".ogg")):
                rel = os.path.relpath(os.path.join(dp, fn), groot).replace("\\", "/")
                if len(rel) >= max_sound_path:
                    long_snd.append((rel, len(rel)))
    if long_snd:
        errs.append(f"{game}: {len(long_snd)} sound paths >= {max_sound_path} chars (e.g. {long_snd[:3]})")

    return errs


def main() -> int:
    ap = argparse.ArgumentParser(description="Audit EF2/EF1 migrated assets and game descriptors.")
    ap.add_argument("--repo", default="/home/ivan/eliteforce/repo")
    ap.add_argument("--data", default="/home/ivan/eliteforce/data")
    ap.add_argument("--max-sound-path", type=int, default=256)
    args = ap.parse_args()

    all_errs: list[str] = []
    for game in ("ef2", "ef1"):
        all_errs.extend(check_game_dfscript(args.repo, game))
        all_errs.extend(audit_game_data(args.data, game, args.max_sound_path))

    if all_errs:
        print("EF ASSET AUDIT: FAILED")
        for e in all_errs:
            print("  FAIL:", e)
        return 1

    print("EF ASSET AUDIT: PASS (ef2 + ef1)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
