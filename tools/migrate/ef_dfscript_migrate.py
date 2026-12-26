#!/usr/bin/env python3
"""Migrate all legacy EF2 and EF1 text/script/data files in data/ to native DF3
.dfscript (@version 1, @kind data|script) and text/en/*.def formats (FMT-01).
"""

from __future__ import annotations

import argparse
import os
import re
import shlex
import shutil
import sys
from pathlib import Path


WIN1252_MAP = {
    0x85: "...",
    0x91: "'",
    0x92: "'",
    0x93: '"',
    0x94: '"',
    0x96: "-",
    0x97: "-",
    0xA0: " ",
}


def decode_clean_text(raw: bytes) -> str:
    out: list[str] = []
    for b in raw:
        if b in WIN1252_MAP:
            out.append(WIN1252_MAP[b])
        elif b == 0x0D:
            continue
        elif b < 0x80:
            out.append(chr(b))
        else:
            out.append(bytes([b]).decode("cp1252", errors="replace"))
    return "".join(out)


def convert_comments_to_hash(text: str, *, is_morpheus: bool = False, is_statemap: bool = False) -> str:
    """Replace // and /* */ comments outside string literals with DF3 # comments."""
    out: list[str] = []
    i = 0
    n = len(text)
    in_dq = False
    in_sq = False

    while i < n:
        ch = text[i]
        if in_dq:
            out.append(ch)
            if ch == "\\" and i + 1 < n:
                out.append(text[i + 1])
                i += 2
                continue
            if ch == '"':
                in_dq = False
            elif ch == "\n":
                in_dq = False
            i += 1
            continue
        if in_sq:
            out.append(ch)
            if ch == "'" or ch == "\n":
                in_sq = False
            i += 1
            continue

        if ch == '"':
            in_dq = True
            out.append(ch)
            i += 1
            continue
        if is_morpheus and ch == "'":
            in_sq = True
            out.append(ch)
            i += 1
            continue

        if ch == "/" and i + 1 < n and text[i + 1] == "/":
            out.append("#")
            i += 2
            while i < n and text[i] != "\n":
                out.append(text[i])
                i += 1
            continue

        if ch == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            buf: list[str] = []
            while i < n:
                if text[i] == "*" and i + 1 < n and text[i + 1] == "/":
                    i += 2
                    break
                buf.append(text[i])
                i += 1
            block = "".join(buf)
            lines = block.split("\n")
            if len(lines) == 1:
                out.append(" ")
            else:
                for li, ln in enumerate(lines):
                    if li > 0:
                        out.append("\n")
                    out.append("# " + ln.strip())
            continue

        out.append(ch)
        i += 1

    res = "".join(out)
    if is_morpheus:
        def repl_inc(m: re.Match[str]) -> str:
            p = m.group(1).replace("\\", "/").strip()
            if p.lower().endswith(".scr"):
                p = p[:-4] + ".dfscript"
            return f'@include "{p.lower()}"'

        res = re.sub(r'(?im)^([ \t]*)#include\s+"([^"]+)"', lambda m: m.group(1) + repl_inc(re.match(r'(.*)', m.group(2))), res)
        # Also catch inline or unquoted #include "foo.scr"
        res = re.sub(
            r'(?i)#include\s+"([^"]+)"',
            lambda m: '@include "' + (m.group(1).replace("\\", "/")[:-4] + ".dfscript"
                                      if m.group(1).lower().endswith(".scr")
                                      else m.group(1).replace("\\", "/")).lower() + '"',
            res,
        )
    if is_statemap:
        def repl_st_inc(m: re.Match[str]) -> str:
            p = m.group(2).replace("\\", "/").strip('"')
            low = p.lower()
            if low.endswith(".st"):
                p = p[:-3] + ".dfscript"
            elif low.endswith(".ai"):
                p = p[:-3] + ".dfscript"
            return f"{m.group(1)}$include {p.lower()}"

        res = re.sub(r'(?im)^([ \t]*)\$include\s+(\S+)', repl_st_inc, res)
    return res


def quote_dfscript_val(val: str) -> str:
    v = val.strip()
    if not v:
        return '""'
    # Bare word allowed by dfscript::Parse (alnum, _, -, ., /) without leading weird chars
    if re.fullmatch(r"[A-Za-z0-9_./+-]+", v) and not v.startswith(("//", "#")):
        return v
    esc = v.replace("\\", "\\\\").replace('"', '\\"')
    return f'"{esc}"'


def format_vec_or_val(key: str, val: str) -> str:
    lk = key.lower()
    if lk in ("origin", "angles", "_setmins", "_setmaxs"):
        parts = val.strip().split()
        if len(parts) == 3:
            try:
                [float(x) for x in parts]
                return f"({parts[0]}, {parts[1]}, {parts[2]})"
            except ValueError:
                pass
    return quote_dfscript_val(val)


def sanitize_key(k: str) -> str:
    s = re.sub(r"[^A-Za-z0-9_]", "_", k.strip())
    if not s or s[0].isdigit():
        s = "k_" + s
    return s


def convert_cam_or_snd(raw_text: str, section_name: str, is_cam: bool) -> str:
    """Convert EF2 .cam (SplinePath) or .snd (SoundManager) to @version 1 / @kind data."""
    lines_out = ["@version 1", "@kind data", "", f"{section_name} {{"]
    idx = 0
    for raw_line in raw_text.splitlines():
        line = raw_line.strip()
        if not line or line.startswith("//") or line.startswith("#") or line.lower() == "end":
            continue
        if not line.lower().startswith("spawn "):
            continue
        try:
            toks = shlex.split(line)
        except ValueError:
            toks = line.split()
        if len(toks) < 2:
            continue
        cls = toks[1]
        prefix = "n" if is_cam else "e"
        lines_out.append(f"\t{prefix}{idx} {{")
        if not is_cam:
            lines_out.append(f"\t\tclassname: {quote_dfscript_val(cls)}")
        seen_keys: set[str] = set()
        ti = 2
        while ti + 1 < len(toks):
            k = toks[ti]
            v = toks[ti + 1]
            ti += 2
            lk = k.lower()
            if lk == "classname" or lk in seen_keys:
                continue
            seen_keys.add(lk)
            lines_out.append(f"\t\t{k}: {format_vec_or_val(k, v)}")
        lines_out.append("\t}")
        idx += 1
    lines_out.append("}")
    lines_out.append("")
    return "\n".join(lines_out)


def convert_kfc(raw_text: str) -> str:
    """Convert EF2 .kfc keyframe camera to @version 1 / @kind data."""
    clean = re.sub(r"//[^\n]*", "", raw_text)
    fc_m = re.search(r"(?i)framecount\s+(\d+)", clean)
    frame_blocks = re.findall(r"(?is)Frame\s+(\d+)\s*\{([^}]*)\}", clean)
    frame_count = int(fc_m.group(1)) if fc_m else len(frame_blocks)

    out = ["@version 1", "@kind data", "", "keyframe_camera {", "\tpath_0 {", f"\t\tframecount: {frame_count}"]
    for fnum, body in frame_blocks:
        pos_m = re.search(r"(?i)position\s+([-\d.eE+]+)\s+([-\d.eE+]+)\s+([-\d.eE+]+)", body)
        quat_m = re.search(r"(?i)quaternion\s+([-\d.eE+]+)\s+([-\d.eE+]+)\s+([-\d.eE+]+)\s+([-\d.eE+]+)", body)
        fov_m = re.search(r"(?i)fov\s+([-\d.eE+]+)", body)
        out.append(f"\t\tf{fnum} {{")
        if pos_m:
            out.append(f"\t\t\tposition: ({pos_m.group(1)}, {pos_m.group(2)}, {pos_m.group(3)})")
        if quat_m:
            out.append(f"\t\t\tquaternion: ({quat_m.group(1)}, {quat_m.group(2)}, {quat_m.group(3)}, {quat_m.group(4)})")
        if fov_m:
            out.append(f"\t\t\tfov: {fov_m.group(1)}")
        out.append("\t\t}")
    out.append("\t}")
    out.append("}")
    out.append("")
    return "\n".join(out)


def convert_mus(raw_text: str) -> str:
    """Convert EF2/EF1 .mus soundtrack to @version 1 / @kind data."""
    base_path = ""
    tracks: dict[str, dict[str, str]] = {}
    order: list[str] = []
    for raw_line in raw_text.splitlines():
        line = re.sub(r"//.*", "", raw_line).strip()
        if not line:
            continue
        if line.startswith("!"):
            parts = line[1:].split()
            if len(parts) >= 2:
                mood = parts[0].lower()
                prop = parts[1].lower()
                val = parts[2] if len(parts) >= 3 else "yes"
                if mood in tracks:
                    tracks[mood][prop] = val
            continue
        parts = line.split(None, 1)
        if len(parts) < 2:
            continue
        k = parts[0].lower()
        v = parts[1].strip()
        if k == "path":
            base_path = v.replace("\\", "/").lower()
        else:
            if k not in tracks:
                order.append(k)
                tracks[k] = {}
            tracks[k]["file"] = v.replace("\\", "/")

    out = ["@version 1", "@kind data", "", "music {"]
    if base_path:
        out.append(f"\tpath: {quote_dfscript_val(base_path)}")
    out.append("\ttracks {")
    for mood in order:
        info = tracks[mood]
        mkey = sanitize_key(mood)
        out.append(f"\t\t{mkey} {{")
        if "file" in info:
            out.append(f"\t\t\tfile: {quote_dfscript_val(info['file'])}")
        for pk in ("loop", "volume", "fadetime"):
            if pk in info:
                out.append(f"\t\t\t{pk}: {quote_dfscript_val(info[pk])}")
        out.append("\t\t}")
    out.append("\t}")
    out.append("}")
    out.append("")
    return "\n".join(out)


def convert_game_cfg(raw_text: str) -> str:
    out = ["@version 1", "@kind data", "", "# EF2 single-player gameplay cvar defaults.", "", "cvars {"]
    seen: set[str] = set()
    for raw_line in raw_text.splitlines():
        line = re.sub(r"//.*", "", raw_line).strip()
        if not line:
            continue
        try:
            toks = shlex.split(line)
        except ValueError:
            toks = line.split()
        if len(toks) < 3 or toks[0].lower() not in ("set", "seta", "setd"):
            continue
        k = toks[1]
        v = toks[2]
        lk = k.lower()
        if lk.startswith("mp_") or lk == "introcommand" or lk in seen:
            continue
        seen.add(lk)
        out.append(f"\t{k}: {quote_dfscript_val(v)}")
    out.append("}")
    out.append("")
    return "\n".join(out)


def convert_objectives(raw_text: str) -> str:
    out = ["@version 1", "@kind data", "", "objectives {"]
    cur_name = ""
    seen: set[str] = set()
    for raw_line in raw_text.splitlines():
        line = re.sub(r"//.*", "", raw_line).strip()
        if not line:
            continue
        m = re.match(r'^(\w+)\s+"([^"]*)"', line)
        if not m:
            continue
        k = m.group(1).lower()
        v = m.group(2)
        if k == "name":
            cur_name = sanitize_key(v.lower())
        elif k in ("desc", "text") and cur_name and v and cur_name not in seen:
            seen.add(cur_name)
            out.append(f"\t{cur_name}: {quote_dfscript_val(v)}")
    out.append("}")
    out.append("")
    return "\n".join(out)


def escape_def_str(s: str) -> str:
    return s.replace("\\", "\\\\").replace('"', '\\"').replace("\n", "\\n")


def convert_loc_to_def(raw_text: str) -> str:
    out: list[str] = []
    seen: set[str] = set()
    for raw_line in raw_text.splitlines():
        line = re.sub(r"//.*", "", raw_line).strip()
        if not line:
            continue
        q1 = line.find('"')
        q2 = line.rfind('"')
        if q1 < 0 or q2 <= q1:
            continue
        key = line[:q1].strip().lower()
        val = line[q1 + 1 : q2].strip()
        if not key or not val or key in seen:
            continue
        seen.add(key)
        out.append(f'{key} "{escape_def_str(val)}"')
    return "\n".join(out) + "\n"


def convert_dlg_to_def(raw_text: str) -> str:
    out: list[str] = []
    seen: set[str] = set()
    for raw_line in raw_text.splitlines():
        line = raw_line.strip()
        if not line or line == "DIALOG" or line.startswith("//"):
            continue
        m = re.match(r"^\S+\s+(\S+)\s+(.+)$", line)
        if not m:
            continue
        snd = m.group(1).replace("\\", "/").lower()
        sub = m.group(2).strip()
        if not snd or not sub or snd in seen:
            continue
        seen.add(snd)
        out.append(f'{snd} "{escape_def_str(sub)}"')
    return "\n".join(out) + "\n"


def write_text(path: Path, text: str) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(text, encoding="utf-8", newline="\n")


def migrate_game_dir(root: Path, is_ef1: bool) -> dict[str, int]:
    stats: dict[str, int] = {}

    def bump(k: str, n: int = 1) -> None:
        stats[k] = stats.get(k, 0) + n

    # 1. Convert .loc -> text/en/<stem>.def
    loc_dir = root / "loc" / "eng" / "stringresource"
    if loc_dir.is_dir():
        for p in sorted(loc_dir.glob("*.loc")):
            txt = decode_clean_text(p.read_bytes())
            write_text(root / "text" / "en" / f"{p.stem.lower()}.def", convert_loc_to_def(txt))
            p.unlink()
            bump("loc->def")

    # 2. Convert .dlg / .blg -> text/en/dialog_<stem>.def
    dlg_dir = root / "loc" / "eng" / "dialog"
    if dlg_dir.is_dir():
        by_map: dict[str, list[Path]] = {}
        for p in sorted(dlg_dir.iterdir()):
            if p.suffix.lower() in (".dlg", ".blg"):
                by_map.setdefault(p.stem.lower(), []).append(p)
        for mname, files in by_map.items():
            combined = "\n".join(decode_clean_text(f.read_bytes()) for f in files)
            write_text(root / "text" / "en" / f"dialog_{mname}.def", convert_dlg_to_def(combined))
            for f in files:
                f.unlink()
                bump("dlg->def")

    # 3. Convert .mus -> music/<stem>.dfscript
    mus_dir = root / "music"
    if mus_dir.is_dir():
        for p in sorted(mus_dir.rglob("*.mus")):
            txt = decode_clean_text(p.read_bytes())
            write_text(p.with_suffix(".dfscript"), convert_mus(txt))
            p.unlink()
            bump("mus->dfscript")

    # 4. Convert .cam and .kfc -> cams/<stem>.dfscript
    cams_dir = root / "cams"
    if cams_dir.is_dir():
        for p in sorted(cams_dir.glob("*.cam")):
            txt = decode_clean_text(p.read_bytes())
            write_text(p.with_suffix(".dfscript"), convert_cam_or_snd(txt, "camera_path", is_cam=True))
            p.unlink()
            bump("cam->dfscript")
        for p in sorted(cams_dir.glob("*.kfc")):
            txt = decode_clean_text(p.read_bytes())
            write_text(p.with_suffix(".dfscript"), convert_kfc(txt))
            p.unlink()
            bump("kfc->dfscript")

    # 5. Convert maps/*.snd -> sound/maps/<stem>.dfscript
    maps_dir = root / "maps"
    if maps_dir.is_dir():
        for p in sorted(maps_dir.glob("*.snd")):
            txt = decode_clean_text(p.read_bytes())
            write_text(root / "sound" / "maps" / f"{p.stem.lower()}.dfscript",
                       convert_cam_or_snd(txt, "sound_manager", is_cam=False))
            p.unlink()
            bump("snd->dfscript")

    # 6. Convert .cin -> cins/<stem>.dfscript (@kind script)
    cins_dir = root / "cins"
    if cins_dir.is_dir():
        for p in sorted(cins_dir.glob("*.cin")):
            txt = decode_clean_text(p.read_bytes())
            body = convert_comments_to_hash(txt)
            write_text(p.with_suffix(".dfscript"), "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            p.unlink()
            bump("cin->dfscript")

    # 7. Convert global/* (.gdb, .gpf, .cfg, objectiveslist.txt, behaviorpackages.txt, other .txt)
    glob_dir = root / "global"
    if glob_dir.is_dir():
        gdb = glob_dir / "gameplay.gdb"
        if gdb.is_file():
            body = convert_comments_to_hash(decode_clean_text(gdb.read_bytes()))
            write_text(glob_dir / "gameplay_db.dfscript", "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            gdb.unlink()
            bump("gdb->dfscript")

        gpf = glob_dir / "gameplay.gpf"
        if gpf.is_file():
            body = convert_comments_to_hash(decode_clean_text(gpf.read_bytes()))
            write_text(glob_dir / "gameplay_formulas.dfscript", "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            gpf.unlink()
            bump("gpf->dfscript")

        gcfg = glob_dir / "game.cfg"
        if gcfg.is_file():
            write_text(glob_dir / "game.dfscript", convert_game_cfg(decode_clean_text(gcfg.read_bytes())))
            gcfg.unlink()
            bump("cfg->dfscript")

        obj = glob_dir / "objectiveslist.txt"
        if obj.is_file():
            write_text(glob_dir / "objectiveslist.dfscript", convert_objectives(decode_clean_text(obj.read_bytes())))
            obj.unlink()
            bump("obj->dfscript")

        # Remaining global/*.txt -> .dfscript (@kind script)
        for p in sorted(glob_dir.glob("*.txt")):
            body = convert_comments_to_hash(decode_clean_text(p.read_bytes()))
            write_text(p.with_suffix(".dfscript"), "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            p.unlink()
            bump("txt->dfscript")

        # Delete dead retail/MP .cfg files (medium/low/fast/slow/mp_*/default*.cfg)
        for p in sorted(glob_dir.glob("*.cfg")):
            p.unlink()
            bump("dead_cfg_removed")

    # 8. Convert precache/server/*.txt -> .dfscript (@kind script)
    pre_dir = root / "precache"
    if pre_dir.is_dir():
        for p in sorted(pre_dir.rglob("*.txt")):
            body = convert_comments_to_hash(decode_clean_text(p.read_bytes()))
            write_text(p.with_suffix(".dfscript"), "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            p.unlink()
            bump("precache->dfscript")

    # 9. Convert all .st and .ai state machines -> .dfscript (@kind script)
    for ext in ("*.st", "*.ai"):
        for p in sorted(root.rglob(ext)):
            body = convert_comments_to_hash(decode_clean_text(p.read_bytes()), is_statemap=True)
            write_text(p.with_suffix(".dfscript"), "@version 1\n@kind script\n\n" + body.lstrip("\n"))
            p.unlink()
            bump("st/ai->dfscript")

    # 10. Convert all Morpheus .scr scripts -> .dfscript (@kind script)
    for p in sorted(root.rglob("*.scr")):
        if p.parts[-2:] == ("ui", "bind.scr"):
            p.unlink()
            bump("dead_ui_removed")
            continue
        body = convert_comments_to_hash(decode_clean_text(p.read_bytes()), is_morpheus=True)
        write_text(p.with_suffix(".dfscript"), "@version 1\n@kind script\n\n" + body.lstrip("\n"))
        p.unlink()
        bump("scr->dfscript")

    # 11. Remove dead retail .urc files & legacy EF1 fallback .webm videos (replaced by 3D Vulkan cinematics)
    for p in sorted(root.rglob("*.urc")):
        p.unlink()
        bump("dead_urc_removed")
    if is_ef1:
        vdir = root / "video"
        if vdir.is_dir():
            for p in sorted(vdir.glob("*.webm")):
                p.unlink()
                bump("ef1_webm_removed")

    # Prune empty directories left behind (e.g. loc/eng/ui, loc/eng/dialog, ui/, video/)
    for dp, _, _ in os.walk(root, topdown=False):
        p = Path(dp)
        if p == root:
            continue
        try:
            if not any(p.iterdir()):
                p.rmdir()
        except OSError:
            pass

    return stats


def main() -> int:
    ap = argparse.ArgumentParser(description="Migrate EF2/EF1 data/ legacy formats to DF3 .dfscript + .def")
    ap.add_argument("--data-dir", default="/home/ivan/eliteforce/data")
    args = ap.parse_args()
    data = Path(args.data_dir)

    for g, is_ef1 in (("ef2", False), ("ef1", True)):
        gdir = data / g
        if not gdir.is_dir():
            continue
        st = migrate_game_dir(gdir, is_ef1=is_ef1)
        print(f"[{g}] migrated:", ", ".join(f"{k}={v}" for k, v in sorted(st.items())))
    return 0


if __name__ == "__main__":
    sys.exit(main())
