#!/usr/bin/env python3
"""Generate EF1 English subtitle .def tables from retail BaseEF .pk3 archives.

Reads English BehavEd precache tables (real_scripts/<map>/*.pre, excluding
deutsch/francais) from retail BaseEF/*.pk3 archives, maps captions onto every
EF1 stitched episode (s01e01_borg_prologue .. s01e08_the_forge) plus the
uss_voyager hub (preserving EF2-sourced s01e09_borg_sphere), and writes
data/ef1/text/en/dialog_<world>.def in the exact key "text" format read by
LoadEf2Localization / ParseDefTable.
"""

import argparse
import glob
import json
import os
import re
import sys
import zipfile


# Legacy retail part maps from games/ef1/campaign.dfscript whose scripts/audio
# belong to each stitched episode even when not stitched as BSP parts.
LEGACY_PARTS = {
    "s01e03_stasis_vessel": ["voy6", "voy7", "voy8"],
    "s01e04_scavenger_ship": ["voy9"],
    "s01e05_borg_cube": ["voy13", "voy14"],
}

# Ambient hub dialogue referenced by engine code (hub_schedule.cpp).
EXTRA_WORLD_SOUNDS = {
    "uss_voyager": [
        "sound/vox_d/telsia/dn1/gravity.mp3",
    ],
}

VOICE_REF_RE = re.compile(
    r'["\'](sound/(?:voice|vox_d)/[^"\']+\.(?:mp3|wav))["\']',
    re.IGNORECASE,
)
PRE_LINE_RE = re.compile(r'^"?([^"\s]+)"?\s+"(.*)"(?:\s+\S.*)?$')


def sanitize_caption(raw: str) -> str:
    """Normalize Windows-1252 punctuation and escape quotes for .def tables."""
    # Map smart quotes/dashes to plain ASCII so bitmap and TTF fonts match.
    trans = str.maketrans({
        "\u2018": "'",
        "\u2019": "'",
        "\u201c": '"',
        "\u201d": '"',
        "\u2013": "-",
        "\u2014": "-",
        "\u2026": "...",
        "\u00a0": " ",
        "\r": " ",
        "\n": " ",
    })
    s = raw.translate(trans).strip()
    # Collapse double spaces introduced by line breaks; preserve intentional prose.
    s = re.sub(r"\s{3,}", "  ", s)
    # Escape backslashes that are not already \n or \" and escape double quotes.
    s = s.replace('\\"', '"')
    s = s.replace('"', '\\"')
    return s


def load_retail_pre_captions(retail_dir: str) -> tuple[dict[str, dict[str, str]], dict[str, str]]:
    """Return (captions_by_mapdir, global_captions_by_stem) from BaseEF/*.pk3."""
    pk3s = sorted(glob.glob(os.path.join(retail_dir, "*.pk3")))
    if not pk3s:
        raise FileNotFoundError(f"No .pk3 archives found in {retail_dir}")

    by_map: dict[str, dict[str, str]] = {}
    global_by_stem: dict[str, str] = {}

    for pk3 in pk3s:
        with zipfile.ZipFile(pk3) as zf:
            for name in sorted(zf.namelist()):
                low = name.lower()
                if not low.endswith(".pre"):
                    continue
                if "deutsch" in low or "francais" in low:
                    continue
                parts = low.split("/")
                mapdir = parts[1] if len(parts) >= 3 and parts[0] == "real_scripts" else ""
                text = zf.read(name).decode("cp1252", errors="replace")
                for line in text.splitlines():
                    s = line.strip()
                    if not s or s.startswith("//") or s.startswith("#"):
                        continue
                    if re.search(r"\bNOTEXT\b", s):
                        continue
                    m = PRE_LINE_RE.match(s)
                    if not m:
                        continue
                    snd = m.group(1).lower().replace("\\", "/")
                    if snd.startswith("@"):
                        continue
                    cap = sanitize_caption(m.group(2))
                    if not cap:
                        continue
                    by_map.setdefault(mapdir, {})[snd] = cap
                    stem = os.path.splitext(snd)[0]
                    global_by_stem[stem] = cap

    return by_map, global_by_stem


def scan_script_voice_refs(ef1_data_dir: str, world_id: str) -> set[str]:
    """Collect all sound/voice and sound/vox_d paths referenced in a world's scripts."""
    refs: set[str] = set()
    candidates = [
        os.path.join(ef1_data_dir, "maps", f"{world_id}.dfscript"),
        os.path.join(ef1_data_dir, "maps", "generated", f"{world_id}_hub_rebind.dfscript"),
    ]
    for path in candidates:
        if not os.path.isfile(path):
            continue
        txt = open(path, encoding="utf-8", errors="replace").read()
        for m in VOICE_REF_RE.finditer(txt):
            refs.add(m.group(1).lower().replace("\\", "/"))
    for extra in EXTRA_WORLD_SOUNDS.get(world_id, []):
        refs.add(extra.lower())
    return refs


def lookup_caption(snd_path: str, global_by_stem: dict[str, str]) -> str | None:
    stem = os.path.splitext(snd_path)[0]
    if stem in global_by_stem:
        return global_by_stem[stem]
    if stem.startswith("sound/vox_d/"):
        alt = "sound/voice/" + stem[len("sound/vox_d/"):]
        if alt in global_by_stem:
            return global_by_stem[alt]
    return None


def add_audio_variants(entries: dict[str, str], snd_path: str, caption: str) -> None:
    """Register both .mp3 and .wav keys because ParseDefTable matches exact extension."""
    stem, ext = os.path.splitext(snd_path)
    entries[snd_path] = caption
    if ext == ".mp3":
        entries[stem + ".wav"] = caption
    elif ext == ".wav":
        entries[stem + ".mp3"] = caption


def generate_subtitles(retail_dir: str, ef1_data_dir: str, groups_path: str) -> dict[str, tuple[int, int]]:
    by_map, global_by_stem = load_retail_pre_captions(retail_dir)
    groups = json.load(open(groups_path, encoding="utf-8"))["ef1"]

    out_dir = os.path.join(ef1_data_dir, "text", "en")
    os.makedirs(out_dir, exist_ok=True)

    stats: dict[str, tuple[int, int]] = {}
    for grp in groups:
        world_id = grp["id"]
        # Preserve EF2-sourced s01e09_borg_sphere subtitle table untouched.
        if grp.get("source") == "ef2" or world_id == "s01e09_borg_sphere":
            continue

        unique_lines: dict[str, str] = {}
        # 1) All captions from each part's BehavEd .pre tables + legacy map dirs.
        map_dirs = [os.path.basename(m).lower() for m in grp.get("maps", [])]
        map_dirs.extend(LEGACY_PARTS.get(world_id, []))
        for md in map_dirs:
            for snd, cap in by_map.get(md, {}).items():
                unique_lines[os.path.splitext(snd)[0]] = cap

        # 2) Any cross-map voice lines referenced directly by the stitched .dfscript.
        script_refs = scan_script_voice_refs(ef1_data_dir, world_id)
        for ref in sorted(script_refs):
            cap = lookup_caption(ref, global_by_stem)
            if cap:
                unique_lines[os.path.splitext(ref)[0]] = cap

        entries: dict[str, str] = {}
        for stem, cap in sorted(unique_lines.items()):
            add_audio_variants(entries, stem + ".mp3", cap)

        # Ensure exact script path keys (including sound/vox_d/...) are present.
        for ref in sorted(script_refs):
            cap = lookup_caption(ref, global_by_stem)
            if cap:
                add_audio_variants(entries, ref, cap)

        out_path = os.path.join(out_dir, f"dialog_{world_id}.def")
        with open(out_path, "w", encoding="utf-8", newline="\n") as fh:
            fh.write(f"# EF1 English dialogue subtitles for {world_id} (generated from BaseEF .pre tables)\n")
            for key in sorted(entries):
                fh.write(f'{key} "{entries[key]}"\n')

        stats[world_id] = (len(unique_lines), len(entries))

    return stats


def main() -> int:
    repo_root = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
    ap = argparse.ArgumentParser(description="Generate EF1 English dialog_*.def subtitle packs.")
    ap.add_argument("--retail", default="/mnt/f/eliteforce/retail/ef1/BaseEF", help="Read-only EF1 BaseEF directory")
    ap.add_argument("--data", default="/home/ivan/eliteforce/data/ef1", help="Runtime EF1 data directory")
    ap.add_argument(
        "--groups",
        default=os.path.join(repo_root, "tools", "migrate", "ef_stitch_groups.json"),
        help="Path to ef_stitch_groups.json",
    )
    args = ap.parse_args()

    stats = generate_subtitles(args.retail, args.data, args.groups)
    for wid, (uniq, total) in stats.items():
        print(f"  dialog_{wid}.def: {uniq} unique lines ({total} .mp3/.wav keys)")
    if any(uniq == 0 for uniq, _ in stats.values()):
        print("ERROR: one or more EF1 subtitle packs produced 0 entries!", file=sys.stderr)
        return 1
    print(f"EF1 SUBTITLES GENERATED: {len(stats)} worlds")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
