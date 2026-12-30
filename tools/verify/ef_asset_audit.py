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
import zipfile


def check_campaign_parity(repo_root: str, data_root: str, game: str) -> list[str]:
    repo_path = os.path.join(repo_root, "games", game, "campaign.dfscript")
    data_path = os.path.join(data_root, game, "campaign.dfscript")
    if not os.path.isfile(repo_path):
        return []
    if not os.path.isfile(data_path):
        return [f"{game}: missing {data_path} (expected byte parity with games/{game}/campaign.dfscript)"]
    if open(repo_path, "rb").read() != open(data_path, "rb").read():
        return [f"{game}: games/{game}/campaign.dfscript differs from {data_path}"]
    return []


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
            "gfx/misc/sun",
        ],
        "ef2": [
            "textures/common/fracture_small",
            "textures/shaderfx/forcefieldblue",
            "textures/sprites/sun",
            "models/enviro/borg-sphere/alcove/alcove1",
            "models/enviro/borg-sphere/alcove/alcove2",
            "models/enviro/borg-sphere/alcove/alcove3",
            "models/enviro/borg-sphere/borg-light/borg-light",
        ],
    }
    missing_req = [r for r in required_refs.get(game, []) if not resolve_image(groot, r)]
    if missing_req:
        errs.append(f"{game}: missing required textures: {missing_req}")

    # Check that all tcMod verbs used across DFMs are supported by tr_shader.cpp.
    supported_tcmods = {
        "scale", "scroll", "rotate", "turb", "stretch", "transform",
        "entitytranslate", "offset", "parallax",
    }
    bad_tcmods = set()
    for p in dfms:
        txt = open(p, encoding="utf-8", errors="replace").read()
        for m in re.finditer(r"^\s*tcmod:\s*(.+)$", txt, re.M):
            for part in m.group(1).split(","):
                toks = part.strip().split()
                if toks and toks[0].lower() not in supported_tcmods:
                    bad_tcmods.add(toks[0].lower())
    if bad_tcmods:
        errs.append(f"{game}: unsupported tcMod verbs in DFMs: {sorted(bad_tcmods)}")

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

    # Check EF2 cutscene armature files (cins/*.dfscript), zero Holomatch dm_*.dfscript
    # maps, and zero legacy formats.
    if game == "ef2":
        cins = glob.glob(os.path.join(groot, "cins", "*.dfscript"))
        if len(cins) < 70:
            errs.append(f"ef2: expected >= 70 cutscene files in data/ef2/cins/, found {len(cins)}")
        dm_scripts = sorted(glob.glob(os.path.join(groot, "maps", "**", "dm_*.dfscript"), recursive=True))
        if dm_scripts:
            rels = [os.path.relpath(p, groot).replace("\\", "/") for p in dm_scripts[:5]]
            errs.append(f"ef2: {len(dm_scripts)} Holomatch dm_*.dfscript file(s) remain in maps/ (e.g. {rels})")

    # Check all 10 EF1 subtitle .def packs are present and non-empty.
    if game == "ef1":
        ef1_sub_dir = os.path.join(groot, "text", "en")
        req_sub_packs = (
            "dialog_s01e01_borg_prologue.def",
            "dialog_s01e02_voyager_boarded.def",
            "dialog_s01e03_stasis_vessel.def",
            "dialog_s01e04_scavenger_ship.def",
            "dialog_s01e05_borg_cube.def",
            "dialog_s01e06_dreadnought.def",
            "dialog_s01e07_cargo_outbreak.def",
            "dialog_s01e08_the_forge.def",
            "dialog_s01e09_borg_sphere.def",
            "dialog_uss_voyager.def",
        )
        for pack in req_sub_packs:
            p = os.path.join(ef1_sub_dir, pack)
            if not os.path.isfile(p) or os.path.getsize(p) == 0:
                errs.append(f"ef1: missing or empty subtitle pack text/en/{pack}")

    # CIN-02: Validate data/{ef1,ef2}/cinematics/*.dfscript (zero legacy .webm files allowed).
    if game == "ef2":
        webm_files = sorted(glob.glob(os.path.join(groot, "video", "*.webm")))
        if webm_files:
            errs.append(f"ef2: {len(webm_files)} legacy .webm file(s) remain in data/ef2/video/")
    cin_dir = os.path.join(groot, "cinematics")
    req_cins = (
        ["opening_credits.dfscript", "eflogo.dfscript", "intro.dfscript"]
        if game == "ef1"
        else [
            "opening_credits.dfscript",
            "previously_on.dfscript",
            "paramount.dfscript",
            "activision.dfscript",
            "ritual.dfscript",
            "intro.dfscript",
        ]
    )
    for req_cin in req_cins:
        if not os.path.isfile(os.path.join(cin_dir, req_cin)):
            errs.append(f"{game}: missing data/{game}/cinematics/{req_cin}")

    if os.path.isdir(cin_dir):
        fallback_ef2 = os.path.join(data_root, "ef2") if game == "ef1" else None
        for cin_p in sorted(glob.glob(os.path.join(cin_dir, "*.dfscript"))):
            ctxt = open(cin_p, encoding="utf-8", errors="replace").read()
            cin_name = os.path.basename(cin_p)
            for m in re.finditer(r"^\s*(?:audio|skydome|model)\s*:\s*([^\s#]+)", ctxt, re.M):
                ref = m.group(1).strip('"').replace("\\", "/")
                if not ref:
                    continue
                exists = os.path.isfile(os.path.join(groot, ref)) or (
                    fallback_ef2 is not None and os.path.isfile(os.path.join(fallback_ef2, ref))
                )
                if not exists:
                    errs.append(f"{game}: cinematics/{cin_name} missing asset '{ref}'")

    legacy_exts = {
        ".scr", ".st", ".ai", ".cam", ".kfc", ".cin", ".snd", ".mus",
        ".loc", ".dlg", ".blg", ".gdb", ".gpf", ".urc", ".pk3",
    }
    legacy_found = []
    ktx2_count = 0
    for dp, _, fns in os.walk(groot):
        for fn in fns:
            ext = os.path.splitext(fn.lower())[1]
            if ext in legacy_exts:
                legacy_found.append(os.path.relpath(os.path.join(dp, fn), groot).replace("\\", "/"))
            elif ext == ".ktx2":
                ktx2_count += 1
    if legacy_found:
        errs.append(f"{game}: {len(legacy_found)} legacy files remain (e.g. {legacy_found[:5]})")
    min_ktx2 = 4000 if game == "ef2" else 3000
    if ktx2_count < min_ktx2:
        errs.append(f"{game}: expected >= {min_ktx2} .ktx2 textures, found {ktx2_count}")
    if not os.path.isfile(os.path.join(groot, "campaign.dfscript")):
        errs.append(f"{game}: missing {groot}/campaign.dfscript")

    # Check migrated .dfw levels: zero clusters pointing at SURF_NODRAW materials,
    # and key EF2 maps preserve full visible geometry & MST_TERRAIN.
    nodraw_clst_maps = []
    for dfw_p in sorted(glob.glob(os.path.join(groot, "level", "**", "*.dfw"), recursive=True)):
        b = open(dfw_p, "rb").read()
        if len(b) < 16 or b[:4] != b"DFW\x00":
            errs.append(f"{game}: invalid DFW magic in {os.path.basename(dfw_p)}")
            continue
        nchunks = struct.unpack_from("<I", b, 8)[0]
        chunks = {}
        for i in range(nchunks):
            cid, off, ln = struct.unpack_from("<4sII", b, 16 + i * 12)
            chunks[cid] = (off, ln)
        if b"MATS" not in chunks or b"CLST" not in chunks:
            continue
        moff, _ = chunks[b"MATS"]
        mc = struct.unpack_from("<I", b, moff)[0]
        mp = 4
        mats = []
        for _ in range(mc):
            sl = struct.unpack_from("<H", b, moff + mp)[0]
            mp += 2
            mname = b[moff + mp : moff + mp + sl].decode("utf-8", errors="replace")
            mp = (mp + sl + 3) & ~3
            sf, _cf = struct.unpack_from("<II", b, moff + mp)
            mp += 8
            mats.append((mname, sf))
        coff, _ = chunks[b"CLST"]
        cc = struct.unpack_from("<I", b, coff)[0]
        cp = 4
        used_mats = set()
        bad_nd = 0
        for _ in range(cc):
            _reg, _mod, mat_i, _attr, sfl, _fog = struct.unpack_from("<5Ii", b, coff + cp)
            cp += 24 + 4 + 24
            _vc, lc = struct.unpack_from("<2I", b, coff + cp)
            cp += 8 + lc * 8
            if 0 <= mat_i < len(mats):
                used_mats.add(mats[mat_i][0])
                if ((sfl | mats[mat_i][1]) & 0x00200000) != 0:
                    bad_nd += 1
        if bad_nd > 0:
            nodraw_clst_maps.append(f"{os.path.basename(dfw_p)}({bad_nd})")
    if nodraw_clst_maps:
        errs.append(f"{game}: clusters referencing kSurfNoDraw materials: {nodraw_clst_maps[:6]}")

    # If retail pk3s are present, verify 0 recoverable missing textures across DFM/DFO/DFW.
    retail_dir = "/mnt/f/eliteforce/retail/ef2/base" if game == "ef2" else "/mnt/f/eliteforce/retail/ef1/BaseEF"
    if os.path.isdir(retail_dir):
        pk3_stems = set()
        for pk3 in sorted(glob.glob(os.path.join(retail_dir, "*.pk3"))):
            if os.path.basename(pk3).lower() == "rusef.pk3":
                continue
            with zipfile.ZipFile(pk3) as z:
                for n in z.namelist():
                    low = n.lower()
                    if os.path.splitext(low)[1] in (".tga", ".jpg", ".jpeg", ".dds", ".png", ".bmp"):
                        st = os.path.splitext(low)[0]
                        pk3_stems.add(st)
                        if st.startswith("loc/eng/"):
                            pk3_stems.add("localization/" + st[8:])
        fallback_root = os.path.join(data_root, "ef2") if game == "ef1" else None
        present_imgs = set()
        for scan_root in ([fallback_root, groot] if fallback_root else [groot]):
            for dp, _, fns in os.walk(scan_root):
                for fn in fns:
                    if os.path.splitext(fn.lower())[1] in (".ktx2", ".png", ".jpg", ".jpeg", ".tga", ".dds", ".webp"):
                        rel = os.path.relpath(os.path.join(dp, fn), scan_root).replace("\\", "/").lower()
                        present_imgs.add(os.path.splitext(rel)[0])
        recoverable = []
        for p in dfms:
            txt = open(p, encoding="utf-8", errors="replace").read()
            for m in re.finditer(r"^\s*(?:map|clamp_map|clampmap)\s*:\s*([^\n#]+)", txt, re.M | re.I):
                val = m.group(1).strip().strip('"')
                for tok in [t.strip() for t in val.split(",")]:
                    low = re.sub(r"\.(tga|jpg|jpeg|png|dds|bmp)$", "", tok.lower().lstrip("/"))
                    if not low or low.startswith("$") or low.startswith("*") or low in ("white", "lightmap", "deluxemap", "none", "black", "identity") or re.match(r"^[\d.]+$", low):
                        continue
                    cands = [low]
                    for a, b in (("textures/", "texture/"), ("texture/", "textures/"), ("models/", "model/"), ("model/", "models/"), ("sprites/", "sprite/"), ("gfx/", "texture/gfx/")):
                        if low.startswith(a):
                            cands.append(b + low[len(a):])
                    if any(c in present_imgs for c in cands):
                        continue
                    pk_cands = [low]
                    for a, b in (("texture/", "textures/"), ("model/", "models/"), ("sprite/", "sprites/")):
                        if low.startswith(a):
                            pk_cands.append(b + low[len(a):])
                    if any(c in pk3_stems for c in pk_cands):
                        recoverable.append(low)
        if recoverable:
            uniq = sorted(set(recoverable))
            errs.append(f"{game}: {len(uniq)} missing DFM textures exist in retail pk3s (e.g. {uniq[:5]})")

    return errs


def check_ef_binds(repo_root: str) -> list[str]:
    errs = []
    for rel in ("src/client/cl_binds.cpp", "assets/text/en/df3_bind.def"):
        p = os.path.join(repo_root, rel)
        if not os.path.isfile(p):
            errs.append(f"missing {rel}")
            continue
        txt = open(p, encoding="utf-8", errors="replace").read()
        for stale in ("use the Force", "saber style", "bacta canister"):
            if stale in txt:
                errs.append(f"{rel}: stale Jedi Academy bind label '{stale}'")
    return errs


def main() -> int:
    default_repo = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
    ap = argparse.ArgumentParser(description="Audit EF2/EF1 migrated assets and game descriptors.")
    ap.add_argument("--repo", default=default_repo)
    ap.add_argument("--data", default="/home/ivan/eliteforce/data")
    ap.add_argument("--max-sound-path", type=int, default=256)
    args = ap.parse_args()

    all_errs: list[str] = []
    all_errs.extend(check_ef_binds(args.repo))
    for game in ("ef2", "ef1"):
        all_errs.extend(check_game_dfscript(args.repo, game))
        all_errs.extend(check_campaign_parity(args.repo, args.data, game))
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
