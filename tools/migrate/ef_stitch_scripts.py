#!/usr/bin/env python3
"""STITCH-01: Morpheus script, music, and .cam/.kfc/.cin merger for stitched worlds.

Merges sections 0..N-1 scripts into data/<game>/maps/<world>.dfscript:
  - Hoists shared @includes (global_scripts, igm_common, ef1_scripts/common) once
    at the top and dynamically builds a Global Symbol Allowlist.
  - Rewrites map-local includes and inline section 1..N-1 scripts with token-safe
    s<pi>_ prefixing (functions, prototypes, section global vars, $entity names,
    thread/callback strings, camera/cinematic refs).
  - Transforms inline world coordinates via newPos = oldPos * partScale + off.
  - Shifts .cam, standalone .kfc, and .cin Origins without double-shifting .cin-owned
    .kfc files (scaling .cin-owned .kfc keyframes by partScale only).
  - Switches section soundtrack(...) and runs thread s<pi>_main() once on first entry.
  - Audits intra- and inter-episode transition connectivity.
"""

from __future__ import annotations

import argparse
import json
import math
import re
import shutil
import sys
from pathlib import Path

SHARED_INCLUDE_PREFIXES = (
    "maps/global_scripts/",
    "maps/igm_common/",
    "maps/ef1_scripts/common/",
)

BUILTIN_GLOBAL_ALLOWLIST = frozenset({
    "null", "none", "default", "levelcomplete",
    "player", "world", "sky", "cam",
    "main", "precache",
    "void", "float", "string", "entity", "vector",
    "if", "else", "while", "for", "return", "thread",
    "wait", "waitfor", "waitforplayer", "waitforthread", "waitforsound",
    "waitfordialog", "goto", "break", "continue", "true", "false",
})

THREAD_ARG_METHODS = frozenset({
    "setthread", "usethread", "killthread", "skipthread", "endthread",
    "setendthread", "onuse", "onkill", "onblock", "ondamage", "ondeath",
    "onreach",
})

THREAD_ARG_FUNCS = frozenset({
    "skipthread", "killthread", "waitforthread",
})

GLOBAL_CALLBACK_FUNCS = frozenset({
    "globalcommon_onuse", "globalcommon_ondamage", "globalcommon_onblock",
    "globalcommon_ontouch", "globalcommon_ondeath",
})

WORLD_COORD_METHODS = frozenset({
    "origin", "warp", "movetopos", "startatorigin",
})

CAM_LOAD_CALLS = frozenset({"load", "loadkfc", "playkfcpath"})
CIN_LOAD_CALLS = frozenset({"createcinematic", "loadcinematic"})

ENTITY_THREAD_KEYS = frozenset({
    "thread", "killthread", "usethread", "spawnthread",
    "changethread", "pickup_thread", "endthread", "skipthread",
})

ENTITY_TARGET_KEYS = frozenset({"targetname", "target", "killtarget"})

RE_VEC3_CONTENT = re.compile(
    r"^\s*([-+]?(?:\d+(?:\.\d*)?|\.\d+))\s+([-+]?(?:\d+(?:\.\d*)?|\.\d+))\s+([-+]?(?:\d+(?:\.\d*)?|\.\d+))\s*$"
)


def clean_map_key(raw: str) -> str:
    s = raw.strip().replace("\\", "/").lower()
    if s.startswith("maps/"):
        s = s[5:]
    elif s.startswith("level/"):
        s = s[6:]
    if "$" in s:
        s = s.split("$", 1)[0]
    for ext in (".bsp", ".dfw"):
        if s.endswith(ext):
            s = s[:-4]
    return s


def stitch_map_id(raw: str) -> str:
    s = clean_map_key(raw)
    return re.sub(r"[/\\ -]", "_", s)


def is_shared_include(inc_path: str) -> bool:
    norm = inc_path.strip().replace("\\", "/").lower()
    if "/ent_cin_igm" in norm:
        return False
    return any(norm.startswith(p) for p in SHARED_INCLUDE_PREFIXES)


def resolve_vfs_file(root: Path, rel_path: str, extra_root: Path | None = None) -> Path | None:
    rel_norm = rel_path.strip().replace("\\", "/").lstrip("/")
    bases = [root]
    if extra_root is not None and extra_root != root:
        bases.append(extra_root)
    for base in bases:
        direct = base / rel_norm
        if direct.is_file():
            return direct
        parts = Path(rel_norm).parts
        cur = base
        ok = True
        for part in parts:
            cand = cur / part
            if cand.exists():
                cur = cand
                continue
            if not cur.is_dir():
                ok = False
                break
            low = part.lower()
            matched = None
            for child in cur.iterdir():
                if child.name.lower() == low:
                    matched = child
                    break
            if matched is None:
                ok = False
                break
            cur = matched
        if ok and cur.is_file():
            return cur
    return None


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


def tokenize_morpheus(text: str) -> list[tuple[str, str]]:
    """Tokenize Morpheus .dfscript preserving all whitespace and comments losslessly."""
    tokens: list[tuple[str, str]] = []
    i = 0
    n = len(text)
    while i < n:
        ch = text[i]
        if ch == "\n":
            tokens.append(("NL", "\n"))
            i += 1
        elif ch in " \t\r":
            j = i + 1
            while j < n and text[j] in " \t\r":
                j += 1
            tokens.append(("WS", text[i:j]))
            i = j
        elif ch == "#":
            j = text.find("\n", i)
            if j < 0:
                j = n
            tokens.append(("COMMENT", text[i:j]))
            i = j
        elif ch == '"':
            j = i + 1
            while j < n:
                if text[j] == "\\" and j + 1 < n:
                    j += 2
                elif text[j] == '"':
                    j += 1
                    break
                elif text[j] == "\n":
                    break
                else:
                    j += 1
            tokens.append(("STRING", text[i:j]))
            i = j
        elif ch == "'":
            j = i + 1
            while j < n and text[j] != "'" and text[j] != "\n":
                j += 1
            if j < n and text[j] == "'":
                j += 1
            tokens.append(("VECTOR", text[i:j]))
            i = j
        elif ch == "$" and i + 1 < n and (text[i + 1].isalpha() or text[i + 1] == "_"):
            j = i + 2
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            tokens.append(("ENTITY", text[i:j]))
            i = j
        elif ch == "@" and i + 1 < n and text[i + 1].isalpha():
            j = i + 2
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            tokens.append(("PREPROC", text[i:j]))
            i = j
        elif ch.isalpha() or ch == "_":
            j = i + 1
            while j < n and (text[j].isalnum() or text[j] == "_"):
                j += 1
            tokens.append(("IDENT", text[i:j]))
            i = j
        elif ch.isdigit() or (ch == "." and i + 1 < n and text[i + 1].isdigit()):
            j = i + 1
            while j < n and (text[j].isdigit() or text[j] == "."):
                j += 1
            tokens.append(("NUMBER", text[i:j]))
            i = j
        else:
            matched = ch
            for op in ("+=", "-=", "*=", "/=", "&=", "|=", "++", "--", "&&", "||", "<=", ">=", "==", "!=", "..."):
                if text.startswith(op, i):
                    matched = op
                    break
            tokens.append(("PUNCT", matched))
            i += len(matched)
    return tokens


def unquote(tok_val: str) -> str:
    if len(tok_val) >= 2 and tok_val[0] == '"' and tok_val[-1] == '"':
        return tok_val[1:-1]
    if len(tok_val) >= 2 and tok_val[0] == "'" and tok_val[-1] == "'":
        return tok_val[1:-1]
    return tok_val


def fmt_num(v: float) -> str:
    if abs(v) < 1e-6:
        v = 0.0
    if abs(v - round(v)) < 1e-4:
        return f"{round(v):.2f}" if "." in f"{v}" else f"{int(round(v))}"
    return f"{v:.3f}".rstrip("0").rstrip(".")


def transform_vec3_str(raw: str, scale: float, off: tuple[float, float, float]) -> str | None:
    m = RE_VEC3_CONTENT.match(raw)
    if not m:
        return None
    x = float(m.group(1)) * scale + off[0]
    y = float(m.group(2)) * scale + off[1]
    z = float(m.group(3)) * scale + off[2]
    return f"{x:.2f} {y:.2f} {z:.2f}"


def extract_top_level_decls(tokens: list[tuple[str, str]]) -> tuple[set[str], set[str], set[str]]:
    """Extract top-level (func_defs, func_protos, gvars) at brace depth 0."""
    func_defs: set[str] = set()
    func_protos: set[str] = set()
    gvars: set[str] = set()
    types = {"void", "float", "string", "entity", "vector"}
    sig = [(idx, k, v) for idx, (k, v) in enumerate(tokens) if k not in ("WS", "NL", "COMMENT")]

    depth = 0
    i = 0
    m = len(sig)
    while i < m:
        _, k, v = sig[i]
        if k == "PUNCT" and v == "{":
            depth += 1
            i += 1
            continue
        if k == "PUNCT" and v == "}":
            depth = max(0, depth - 1)
            i += 1
            continue
        if depth == 0 and k == "IDENT" and v.lower() in types and i + 2 < m:
            _, nk, nv = sig[i + 1]
            if nk == "IDENT":
                _, tk, tv = sig[i + 2]
                if tk == "PUNCT" and tv == "(":
                    # Scan past balanced (...) to see if followed by '{' (definition) or ';' (prototype).
                    j = i + 3
                    pdepth = 1
                    while j < m and pdepth > 0:
                        if sig[j][1] == "PUNCT" and sig[j][2] == "(":
                            pdepth += 1
                        elif sig[j][1] == "PUNCT" and sig[j][2] == ")":
                            pdepth -= 1
                        j += 1
                    if j < m and sig[j][1] == "PUNCT" and sig[j][2] == "{":
                        func_defs.add(nv)
                    else:
                        func_protos.add(nv)
                    i = j
                    continue
                else:
                    # Variable list: float a = 1, b = 2;
                    gvars.add(nv)
                    j = i + 2
                    pdepth = 0
                    while j < m:
                        _, jk, jv = sig[j]
                        if jk == "PUNCT" and jv == "(":
                            pdepth += 1
                        elif jk == "PUNCT" and jv == ")":
                            pdepth = max(0, pdepth - 1)
                        elif jk == "PUNCT" and jv == ";" and pdepth == 0:
                            break
                        elif jk == "PUNCT" and jv == "," and pdepth == 0 and j + 1 < m:
                            if sig[j + 1][1] == "IDENT":
                                gvars.add(sig[j + 1][2])
                        j += 1
                    i = j + 1
                    continue
        i += 1
    return func_defs, func_protos, gvars


def build_global_symbol_allowlist(
    shared_includes: list[str],
    sroot: Path,
    shared_root: Path | None,
) -> set[str]:
    allow = set(BUILTIN_GLOBAL_ALLOWLIST)
    # Also scan all standard shared script directories so cross-file calls stay safe.
    scan_files: list[Path] = []
    seen_paths: set[Path] = set()
    for inc in shared_includes:
        p = resolve_vfs_file(sroot, inc, shared_root)
        if p is not None and p not in seen_paths:
            seen_paths.add(p)
            scan_files.append(p)
    for rel_dir in SHARED_INCLUDE_PREFIXES:
        d = sroot / rel_dir.rstrip("/")
        if d.is_dir():
            for p in sorted(d.glob("*.dfscript")):
                low_name = p.name.lower()
                if "synopsis" in low_name or low_name.startswith("ent_cin_igm"):
                    continue
                if p not in seen_paths:
                    seen_paths.add(p)
                    scan_files.append(p)
    for p in scan_files:
        txt = strip_dfscript_header(p.read_text(encoding="utf-8", errors="replace"))
        toks = tokenize_morpheus(txt)
        func_defs, _protos, gvars = extract_top_level_decls(toks)
        for fn in func_defs:
            allow.add(fn.lower())
        for gv in gvars:
            allow.add(gv.lower())
    return allow


def collect_section_sources(
    part_map: str,
    sroot: Path,
    shared_root: Path | None,
    inline_local_includes: bool,
    keep_shared_inplace: bool = False,
    emitted_shared: set[str] | None = None,
) -> tuple[list[str], list[str], list[str]]:
    """Return (shared_includes, source_texts, local_include_paths) for a part."""
    scr_path = resolve_vfs_file(sroot, f"maps/{part_map}.dfscript", shared_root)
    if scr_path is None:
        return [], ["void main()\n{\n    waitforplayer();\n}\n"], []

    shared_incs: list[str] = []
    local_incs: list[str] = []
    seen_local: set[str] = set()
    emitted = emitted_shared if emitted_shared is not None else set()

    def expand_lines(raw_text: str) -> list[str]:
        out_lines: list[str] = []
        for line in raw_text.splitlines():
            m = re.match(r'^\s*[@#]include\s+"([^"]+)"\s*(?:#.*)?$', line)
            if not m:
                out_lines.append(line)
                continue
            inc = m.group(1).strip().replace("\\", "/")
            if is_shared_include(inc):
                shared_incs.append(inc)
                ilow = inc.lower()
                if keep_shared_inplace and ilow not in emitted:
                    emitted.add(ilow)
                    out_lines.append(f'@include "{inc}"')
            else:
                inc_low = inc.lower()
                if inc_low not in seen_local:
                    seen_local.add(inc_low)
                    local_incs.append(inc)
                    if inline_local_includes:
                        p = resolve_vfs_file(sroot, inc, shared_root)
                        if p is not None:
                            inc_body = strip_dfscript_header(p.read_text(encoding="utf-8", errors="replace"))
                            out_lines.append(f"# --- inlined {inc} ---")
                            out_lines.extend(expand_lines(inc_body))
                        continue
                if not inline_local_includes:
                    out_lines.append(line)
        return out_lines

    raw = strip_dfscript_header(scr_path.read_text(encoding="utf-8", errors="replace"))
    body_lines = expand_lines(raw)
    return shared_incs, ["\n".join(body_lines)], local_incs


def rewrite_section_tokens(
    tokens: list[tuple[str, str]],
    pi: int,
    prefix: str,
    part_scale: float,
    off: tuple[float, float, float],
    local_funcs: set[str],
    local_vars: set[str],
    global_allow_lower: set[str],
    external_redirects: dict[str, str],
    intra_map_keys: set[str],
    cam_refs: set[tuple[int, str]],
    cin_refs: set[tuple[int, str]],
    detected_soundtracks: list[str],
) -> str:
    """Rewrite a single source's token stream for section pi."""
    do_prefix = (pi >= 1 and bool(prefix))
    do_geom = (abs(part_scale - 1.0) > 1e-6) or (abs(off[0]) > 1e-4) or (abs(off[1]) > 1e-4) or (abs(off[2]) > 1e-4)

    sig_indices = [idx for idx, (k, _) in enumerate(tokens) if k not in ("WS", "NL", "COMMENT")]
    sig_pos_map = {idx: pos for pos, idx in enumerate(sig_indices)}

    def prev_sig(idx: int, step: int = 1) -> tuple[int, str, str] | None:
        pos = sig_pos_map.get(idx)
        if pos is None or pos - step < 0:
            return None
        ti = sig_indices[pos - step]
        return ti, tokens[ti][0], tokens[ti][1]

    def next_sig(idx: int, step: int = 1) -> tuple[int, str, str] | None:
        pos = sig_pos_map.get(idx)
        if pos is None or pos + step >= len(sig_indices):
            return None
        ti = sig_indices[pos + step]
        return ti, tokens[ti][0], tokens[ti][1]

    def parse_call_args(open_paren_sig_pos: int) -> tuple[list[list[int]], int]:
        """Return list of arg token-index lists and closing ')' sig_pos."""
        args: list[list[int]] = []
        cur: list[int] = []
        depth = 1
        sp = open_paren_sig_pos + 1
        while sp < len(sig_indices):
            ti = sig_indices[sp]
            tk, tv = tokens[ti]
            if tk == "PUNCT" and tv == "(":
                depth += 1
                cur.append(ti)
            elif tk == "PUNCT" and tv == ")":
                depth -= 1
                if depth == 0:
                    if cur:
                        args.append(cur)
                    return args, sp
                cur.append(ti)
            elif tk == "PUNCT" and tv == "," and depth == 1:
                args.append(cur)
                cur = []
            else:
                cur.append(ti)
            sp += 1
        if cur:
            args.append(cur)
        return args, len(sig_indices) - 1

    def prefix_fn_str(s: str) -> str:
        if not do_prefix or not s:
            return s
        low = s.lower()
        if low in global_allow_lower or low.startswith(prefix.lower()):
            return s
        if not re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", s):
            return s
        return prefix + s

    def prefix_ent_str(s: str) -> str:
        if not do_prefix or not s:
            return s
        if s.startswith("$"):
            inner = s[1:]
            low = inner.lower()
            if low in ("player", "world", "sky", "cam") or low.startswith(prefix.lower()):
                return s
            if re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", inner):
                return "$" + prefix + inner
            return s
        low = s.lower()
        if low in ("player", "world", "sky", "cam") or low.startswith(prefix.lower()):
            return s
        if re.match(r"^[A-Za-z_][A-Za-z0-9_]*$", s):
            return prefix + s
        return s

    out = [v for _, v in tokens]

    def set_str_tok(ti: int, new_inner: str):
        if tokens[ti][0] == "STRING":
            out[ti] = f'"{new_inner}"'
        elif tokens[ti][0] == "VECTOR":
            out[ti] = f"'{new_inner}'"

    # Scan call sites in sig_indices for semantic argument rewrites.
    sp = 0
    while sp < len(sig_indices):
        ti = sig_indices[sp]
        tk, tv = tokens[ti]
        if tk == "IDENT" and sp + 1 < len(sig_indices):
            nti = sig_indices[sp + 1]
            if tokens[nti][0] == "PUNCT" and tokens[nti][1] == "(":
                fn_low = tv.lower()
                is_method = (sp >= 1 and tokens[sig_indices[sp - 1]][0] == "PUNCT" and tokens[sig_indices[sp - 1]][1] == ".")
                args, close_sp = parse_call_args(sp + 1)

                if fn_low == "soundtrack" and not is_method and len(args) >= 1 and len(args[0]) == 1:
                    ati = args[0][0]
                    if tokens[ati][0] == "STRING":
                        detected_soundtracks.append(unquote(tokens[ati][1]))

                elif is_method and fn_low in WORLD_COORD_METHODS and do_geom:
                    for arg in args:
                        if len(arg) == 1 and tokens[arg[0]][0] in ("VECTOR", "STRING"):
                            tvec = transform_vec3_str(unquote(tokens[arg[0]][1]), part_scale, off)
                            if tvec is not None:
                                set_str_tok(arg[0], tvec)

                elif is_method and fn_low in CAM_LOAD_CALLS and len(args) >= 1:
                    if len(args[0]) == 1 and tokens[args[0][0]][0] == "STRING":
                        cname = unquote(tokens[args[0][0]][1])
                        if cname and (do_prefix or do_geom):
                            cam_refs.add((pi, cname))
                            set_str_tok(args[0][0], f"s{pi}_{cname}")
                    if fn_low == "playkfcpath" and len(args) >= 3 and do_geom:
                        for arg in args[2:]:
                            if len(arg) == 1 and tokens[arg[0]][0] in ("VECTOR", "STRING"):
                                tvec = transform_vec3_str(unquote(tokens[arg[0]][1]), part_scale, off)
                                if tvec is not None:
                                    set_str_tok(arg[0], tvec)

                elif not is_method and fn_low == "loadkfc" and len(args) >= 1:
                    if len(args[0]) == 1 and tokens[args[0][0]][0] == "STRING":
                        cname = unquote(tokens[args[0][0]][1])
                        if cname and (do_prefix or do_geom):
                            cam_refs.add((pi, cname))
                            set_str_tok(args[0][0], f"s{pi}_{cname}")

                elif not is_method and fn_low in CIN_LOAD_CALLS and len(args) >= 1:
                    if len(args[0]) == 1 and tokens[args[0][0]][0] == "STRING":
                        cname = unquote(tokens[args[0][0]][1])
                        if cname and (do_prefix or do_geom):
                            cin_refs.add((pi, cname))
                            set_str_tok(args[0][0], f"s{pi}_{cname}")

                elif is_method and fn_low in THREAD_ARG_METHODS and len(args) >= 1 and len(args[0]) == 1:
                    ati = args[0][0]
                    if tokens[ati][0] == "STRING":
                        set_str_tok(ati, prefix_fn_str(unquote(tokens[ati][1])))

                elif not is_method and fn_low in THREAD_ARG_FUNCS and len(args) >= 1 and len(args[0]) == 1:
                    ati = args[0][0]
                    if tokens[ati][0] == "STRING":
                        set_str_tok(ati, prefix_fn_str(unquote(tokens[ati][1])))

                elif not is_method and fn_low in GLOBAL_CALLBACK_FUNCS and len(args) >= 2 and len(args[1]) == 1:
                    ati = args[1][0]
                    if tokens[ati][0] == "STRING":
                        set_str_tok(ati, prefix_fn_str(unquote(tokens[ati][1])))

                elif not is_method and fn_low == "trigger" and len(args) >= 1 and len(args[0]) == 1:
                    ati = args[0][0]
                    if tokens[ati][0] == "STRING":
                        set_str_tok(ati, prefix_ent_str(unquote(tokens[ati][1])))

                elif not is_method and fn_low == "getentity" and len(args) >= 1 and len(args[0]) == 1:
                    ati = args[0][0]
                    if tokens[ati][0] == "STRING":
                        set_str_tok(ati, prefix_ent_str(unquote(tokens[ati][1])))

                elif not is_method and fn_low in ("globalcommon_spawnactor", "globalcommon_spawnscriptmodel"):
                    if len(args) >= 2 and len(args[1]) == 1 and tokens[args[1][0]][0] == "STRING":
                        set_str_tok(args[1][0], prefix_ent_str(unquote(tokens[args[1][0]][1])))
                    if len(args) >= 3 and len(args[2]) == 1 and tokens[args[2][0]][0] in ("VECTOR", "STRING") and do_geom:
                        tvec = transform_vec3_str(unquote(tokens[args[2][0]][1]), part_scale, off)
                        if tvec is not None:
                            set_str_tok(args[2][0], tvec)

                elif not is_method and fn_low == "spawn" and len(args) >= 3:
                    cls_name = unquote(tokens[args[0][0]][1]).lower() if (len(args[0]) == 1 and tokens[args[0][0]][0] == "STRING") else ""
                    ai = 1
                    while ai + 1 < len(args):
                        if len(args[ai]) == 1 and len(args[ai + 1]) == 1 and tokens[args[ai][0]][0] == "STRING":
                            k_str = unquote(tokens[args[ai][0]][1]).lower()
                            v_ti = args[ai + 1][0]
                            v_tok_k, v_tok_v = tokens[v_ti]
                            if k_str == "origin" and do_geom and v_tok_k in ("STRING", "VECTOR"):
                                tvec = transform_vec3_str(unquote(v_tok_v), part_scale, off)
                                if tvec is not None:
                                    set_str_tok(v_ti, tvec)
                            elif k_str in ENTITY_TARGET_KEYS and v_tok_k == "STRING":
                                set_str_tok(v_ti, prefix_ent_str(unquote(v_tok_v)))
                            elif k_str in ENTITY_THREAD_KEYS and v_tok_k == "STRING":
                                set_str_tok(v_ti, prefix_fn_str(unquote(v_tok_v)))
                            elif k_str == "map" and cls_name == "trigger_changelevel" and v_tok_k == "STRING":
                                dest_key = clean_map_key(unquote(v_tok_v))
                                if dest_key not in intra_map_keys and dest_key in external_redirects:
                                    set_str_tok(v_ti, external_redirects[dest_key])
                        ai += 2
        sp += 1

    # Rewrite identifiers, $entities, and thread <fn> calls.
    if do_prefix:
        for idx, (tk, tv) in enumerate(tokens):
            if tk == "ENTITY":
                out[idx] = prefix_ent_str(tv)
            elif tk == "IDENT":
                ps = prev_sig(idx, 1)
                if ps is not None and ps[1] == "PUNCT" and ps[2] == ".":
                    continue
                base_var = tv[:-2] if (len(tv) > 2 and tv[-2:] in ("_x", "_y", "_z")) else ""
                if tv in local_funcs or tv in local_vars or (base_var and base_var in local_vars):
                    low = tv.lower()
                    base_low = base_var.lower() if base_var else ""
                    if (
                        low not in global_allow_lower
                        and (not base_low or base_low not in global_allow_lower)
                        and not low.startswith(prefix.lower())
                    ):
                        out[idx] = prefix + tv

    return "".join(out)


def shift_cam_or_kfc(
    src_path: Path,
    dst_path: Path,
    scale: float,
    off: tuple[float, float, float],
    prefix: str,
    allow_lower: set[str],
    is_cin_owned: bool,
):
    text = src_path.read_text(encoding="utf-8", errors="replace")
    is_kfc = "keyframe_camera" in text
    is_cam = "camera_path" in text
    eff_off = (0.0, 0.0, 0.0) if is_cin_owned else off

    lines = text.splitlines()
    out_lines: list[str] = []
    for line in lines:
        if is_kfc:
            m = re.match(r'^(\s*position:\s*\()\s*([^)]+)\)(\s*)$', line)
            if m:
                coords = [float(x.strip()) for x in m.group(2).split(",")]
                if len(coords) == 3:
                    nx = coords[0] * scale + eff_off[0]
                    ny = coords[1] * scale + eff_off[1]
                    nz = coords[2] * scale + eff_off[2]
                    out_lines.append(f"{m.group(1)}{nx:.4f}, {ny:.4f}, {nz:.4f}){m.group(3)}")
                    continue
        if is_cam:
            m_org = re.match(r'^(\s*origin:\s*\()\s*([^)]+)\)(\s*)$', line)
            if m_org:
                coords = [float(x.strip()) for x in m_org.group(2).split(",")]
                if len(coords) == 3:
                    nx = coords[0] * scale + eff_off[0]
                    ny = coords[1] * scale + eff_off[1]
                    nz = coords[2] * scale + eff_off[2]
                    out_lines.append(f"{m_org.group(1)}{nx:.4f}, {ny:.4f}, {nz:.4f}){m_org.group(3)}")
                    continue
            if prefix:
                m_kv = re.match(r'^(\s*(targetname|target|triggertarget|watch|thread):\s*)(\S+)(\s*)$', line)
                if m_kv:
                    key = m_kv.group(2).lower()
                    val = m_kv.group(3)
                    vlow = val.lower()
                    if key == "thread":
                        if vlow not in allow_lower and not vlow.startswith(prefix.lower()):
                            val = prefix + val
                    elif vlow not in ("player", "world", "sky", "null", "none") and not vlow.startswith(prefix.lower()):
                        val = prefix + val
                    out_lines.append(f"{m_kv.group(1)}{val}{m_kv.group(4)}")
                    continue
        out_lines.append(line)

    dst_path.parent.mkdir(parents=True, exist_ok=True)
    dst_path.write_text("\n".join(out_lines) + "\n", encoding="utf-8")


def shift_cin_file(
    src_path: Path,
    dst_path: Path,
    pi: int,
    scale: float,
    off: tuple[float, float, float],
    sroot: Path,
    groot: Path,
    shared_root: Path | None,
    allow_lower: set[str],
):
    text = src_path.read_text(encoding="utf-8", errors="replace")
    lines = text.splitlines()
    out_lines: list[str] = []
    section = ""
    scale_changed = abs(scale - 1.0) > 1e-6

    for line in lines:
        s = line.strip()
        s_clean = s.split("{", 1)[0].strip()
        if s_clean in ("Origins", "Actors", "Cameras", "Events"):
            section = s_clean
        m_org = re.match(r'^(\s*origin\s+)([-+]?(?:\d+(?:\.\d*)?|\.\d+))\s+([-+]?(?:\d+(?:\.\d*)?|\.\d+))\s+([-+]?(?:\d+(?:\.\d*)?|\.\d+))(\s*)$', line)
        if m_org:
            x, y, z = float(m_org.group(2)), float(m_org.group(3)), float(m_org.group(4))
            if section == "Origins":
                nx = x * scale + off[0]
                ny = y * scale + off[1]
                nz = z * scale + off[2]
                out_lines.append(f"{m_org.group(1)}{nx:.6f} {ny:.6f} {nz:.6f}{m_org.group(5)}")
                continue
            elif section == "Actors" and scale_changed:
                nx = x * scale
                ny = y * scale
                nz = z * scale
                out_lines.append(f"{m_org.group(1)}{nx:.6f} {ny:.6f} {nz:.6f}{m_org.group(5)}")
                continue

        if section == "Cameras" and scale_changed:
            m_cam = re.match(r'^(\s*camfile\s+)"([^"]+)"(\s*)$', line)
            if m_cam:
                kfc_name = m_cam.group(2)
                kfc_src = resolve_vfs_file(sroot, f"cams/{kfc_name}.dfscript", shared_root)
                if kfc_src is not None:
                    new_kfc = f"s{pi}_cin_{kfc_name}"
                    shift_cam_or_kfc(
                        kfc_src,
                        groot / "cams" / f"{new_kfc.lower()}.dfscript",
                        scale,
                        (0.0, 0.0, 0.0),
                        "",
                        allow_lower,
                        is_cin_owned=True,
                    )
                    out_lines.append(f'{m_cam.group(1)}"{new_kfc}"{m_cam.group(3)}')
                    continue

        out_lines.append(line)

    dst_path.parent.mkdir(parents=True, exist_ok=True)
    dst_path.write_text("\n".join(out_lines) + "\n", encoding="utf-8")


def resolve_part_music(part: dict, detected: list[str], sroot: Path, groot: Path, shared_root: Path | None) -> str:
    for st in detected:
        stem = st.strip().replace("\\", "/")
        if not stem:
            continue
        if not stem.lower().startswith("music/"):
            stem = "music/" + stem
        base = stem.rsplit(".", 1)[0] if "." in stem.rsplit("/", 1)[-1] else stem
        src = resolve_vfs_file(sroot, f"{base}.dfscript", shared_root)
        if src is not None:
            dst = groot / "music" / src.name.lower()
            if src != dst:
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
            return f"music/{src.stem}.mus"

    pmap = part["map"]
    cid = part["id"]
    for cand in (f"music/ef1_{cid}.dfscript", f"music/ef1_{pmap}.dfscript", f"music/{pmap}.dfscript"):
        src = resolve_vfs_file(sroot, cand, shared_root)
        if src is not None:
            dst = groot / "music" / src.name.lower()
            if src != dst:
                dst.parent.mkdir(parents=True, exist_ok=True)
                shutil.copy2(src, dst)
            return f"music/{src.stem}.mus"
    return ""


def build_stitch_helper_block(
    parts: list[dict],
    part_music: dict[int, str],
    part_has_main: dict[int, bool],
    world_id: str,
) -> str:
    lines = ["# --- GEO-02 seamless stitched section teleporters & entry threads ---"]
    for p in parts:
        idx = int(p["index"])
        cid = p["id"]
        ox, oy, oz = p["entryOrigin"]
        ang = p["entryAngle"]
        mus = part_music.get(idx, "")
        has_main = part_has_main.get(idx, False)

        lines.extend([
            f"void stitch_enter_{cid}()",
            "{",
            f'    stuffcmd( "setactivesection {idx}\\n" );',
            f'    print( "[stitch] entered section {cid}\\n" );',
        ])
        if mus:
            lines.append(f'    soundtrack( "{mus}" );')
        if idx >= 1 and has_main:
            lines.extend([
                f'    if ( $world.getFloatVar( "stitch_started_s{idx}" ) == 0 )',
                "    {",
                f'        $world.setFloatVar( "stitch_started_s{idx}", 1 );',
                f"        thread s{idx}_main();",
                "    }",
            ])
        lines.extend([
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

    if world_id in ("uss_voyager", "uss_enterprise_e"):
        lines.extend([
            "# === HUB02_REBIND_BEGIN ===",
            f"# M3 ef_hub02_layout.py populates maps/generated/{world_id}_hub_rebind.dfscript",
            "# === HUB02_REBIND_END ===",
            "",
        ])
    return "\n".join(lines)


def merge_world_scripts(
    game: str,
    src_game: str,
    world_id: str,
    manifest: dict,
    data_root: Path,
    external_redirects: dict[str, str] | None = None,
) -> Path:
    groot = data_root / game
    sroot = data_root / src_game
    shared_root = data_root / "shared" if (data_root / "shared").is_dir() else None
    parts = manifest["parts"]
    ext_map = external_redirects or {}
    intra_map_keys = {clean_map_key(p["map"]) for p in parts}

    # 1. Collect all shared @includes across all parts and build Global Symbol Allowlist.
    all_shared_incs: list[str] = []
    seen_shared: set[str] = set()
    emitted_shared: set[str] = set()
    part_sources: dict[int, list[str]] = {}
    part_local_incs: dict[int, list[str]] = {}

    for p in parts:
        idx = int(p["index"])
        p_scale = float(p.get("scale", manifest.get("scale", 1.0)))
        inline_local = (idx >= 1) or (abs(p_scale - 1.0) > 1e-6)
        s_incs, srcs, l_incs = collect_section_sources(
            p["map"], sroot, shared_root, inline_local,
            keep_shared_inplace=(idx == 0),
            emitted_shared=emitted_shared,
        )
        for inc in s_incs:
            ilow = inc.lower()
            if ilow not in seen_shared:
                seen_shared.add(ilow)
                all_shared_incs.append(inc)
        part_sources[idx] = srcs
        part_local_incs[idx] = l_incs

    global_allow_lower = build_global_symbol_allowlist(all_shared_incs, sroot, shared_root)

    # 2. Rewrite each section's scripts with token-safe s<pi>_ prefixing and coordinate scaling.
    section_bodies: list[str] = []
    part_music: dict[int, str] = {}
    part_has_main: dict[int, bool] = {}
    cam_refs: set[tuple[int, str]] = set()
    cin_refs: set[tuple[int, str]] = set()
    part_by_idx = {int(p["index"]): p for p in parts}

    for p in parts:
        idx = int(p["index"])
        p_scale = float(p.get("scale", manifest.get("scale", 1.0)))
        off = tuple(float(v) for v in p["offset"])
        prefix = f"s{idx}_" if idx >= 1 else ""

        local_funcs: set[str] = set()
        local_vars: set[str] = set()
        defined_here: set[str] = set()
        tok_streams: list[list[tuple[str, str]]] = []
        for stxt in part_sources[idx]:
            toks = tokenize_morpheus(stxt)
            tok_streams.append(toks)
            if idx >= 1:
                fdefs, fprotos, gvs = extract_top_level_decls(toks)
                local_funcs.update(fdefs)
                local_funcs.update(fn for fn in fprotos if fn.lower() not in global_allow_lower)
                local_vars.update(gvs)
                defined_here.update(s.lower() for s in (fdefs | gvs))

        # Explicitly prefix section main()/precache() and any symbol defined in section idx >= 1.
        if idx >= 1:
            for fn in ("main", "precache"):
                local_funcs.add(fn)
            part_has_main[idx] = any(
                re.search(r"\bvoid\s+main\s*\(", stxt) is not None for stxt in part_sources[idx]
            )
            sub_allow = global_allow_lower - defined_here - {"main", "precache"}
        else:
            part_has_main[idx] = True
            sub_allow = global_allow_lower

        detected_soundtracks: list[str] = []
        rewritten_chunks = []
        for toks in tok_streams:
            rewritten_chunks.append(
                rewrite_section_tokens(
                    toks, idx, prefix, p_scale, off,
                    local_funcs, local_vars, sub_allow,
                    ext_map, intra_map_keys,
                    cam_refs, cin_refs, detected_soundtracks,
                )
            )
        sec_text = "\n\n".join(c.strip() for c in rewritten_chunks if c.strip())

        # Trigger EF1 info_player_start target on section 0 once waitForPlayer() completes.
        if idx == 0 and src_game == "ef1":
            start_target = manifest.get("startTarget", "").strip()
            if start_target and f'trigger( "${start_target}" )' not in sec_text:
                sec_text = re.sub(
                    r"(wait[Ff]or[Pp]layer\s*\(\s*\)\s*;)",
                    rf'\1\n\ttrigger( "${start_target}" );',
                    sec_text,
                    count=1,
                )

        if idx >= 1 and sec_text:
            sec_text = f"# === Section {idx}: {p['map']} (scale={p_scale:.3g}) ===\n" + sec_text
        if sec_text:
            section_bodies.append(sec_text)

        part_music[idx] = resolve_part_music(p, detected_soundtracks, sroot, groot, shared_root)

    # 3. Shift referenced .cam, standalone .kfc, and .cin files.
    for pi, cname in sorted(cam_refs):
        p = part_by_idx[pi]
        p_scale = float(p.get("scale", manifest.get("scale", 1.0)))
        off = tuple(float(v) for v in p["offset"])
        src_cam = resolve_vfs_file(sroot, f"cams/{cname}.dfscript", shared_root)
        if src_cam is not None:
            dst_cam = groot / "cams" / f"s{pi}_{cname.lower()}.dfscript"
            shift_cam_or_kfc(
                src_cam, dst_cam, p_scale, off,
                f"s{pi}_" if pi >= 1 else "",
                global_allow_lower,
                is_cin_owned=False,
            )

    for pi, cname in sorted(cin_refs):
        p = part_by_idx[pi]
        p_scale = float(p.get("scale", manifest.get("scale", 1.0)))
        off = tuple(float(v) for v in p["offset"])
        src_cin = resolve_vfs_file(sroot, f"cins/{cname}.dfscript", shared_root)
        if src_cin is not None:
            dst_cin = groot / "cins" / f"s{pi}_{cname.lower()}.dfscript"
            shift_cin_file(
                src_cin, dst_cin, pi, p_scale, off,
                sroot, groot, shared_root, global_allow_lower,
            )

    # 4. Assemble final maps/<world_id>.dfscript.
    proto_lines = []
    for p in parts:
        idx = int(p["index"])
        cid = p["id"]
        proto_lines.append(f"void stitch_enter_{cid}();")
        proto_lines.append(f"void stitch_goto_s{idx}();")

    # Emit shared includes from sections 1..N-1 that were not already included in Part 0.
    extra_shared_includes = "\n".join(
        f'@include "{inc}"' for inc in all_shared_incs if inc.lower() not in emitted_shared
    )
    helper_block = build_stitch_helper_block(parts, part_music, part_has_main, world_id)

    pieces = [
        "@version 1\n@kind script",
        f"# GEO-02 / STITCH-01 stitched world: {game}/{world_id} ({len(parts)} parts)",
        "\n".join(proto_lines),
    ]
    if section_bodies:
        pieces.append(section_bodies[0])
    if extra_shared_includes:
        pieces.append(extra_shared_includes)
    pieces.extend(section_bodies[1:])
    pieces.append(helper_block)

    out_scr = groot / "maps" / f"{world_id}.dfscript"
    out_scr.parent.mkdir(parents=True, exist_ok=True)
    out_scr.write_text("\n\n".join(p for p in pieces if p.strip()) + "\n", encoding="utf-8")

    # 5. Merge dialogs, default world music/<world>.dfscript (Part 0), and precache.
    seen_keys: set[str] = set()
    dlg_lines: list[str] = []
    for p in parts:
        dp = resolve_vfs_file(sroot, f"text/en/dialog_{p['map']}.def", shared_root)
        if dp is None:
            continue
        for line in dp.read_text(encoding="utf-8", errors="replace").splitlines():
            s = line.strip()
            if not s or s.startswith("//") or s.startswith("#"):
                continue
            m = re.match(r"^(\S+)\s+(.*)$", s)
            if m:
                k = m.group(1).lower()
                if k not in seen_keys:
                    seen_keys.add(k)
                    dlg_lines.append(line)
    if dlg_lines:
        out_dlg = groot / "text/en" / f"dialog_{world_id}.def"
        out_dlg.parent.mkdir(parents=True, exist_ok=True)
        out_dlg.write_text("\n".join(dlg_lines) + "\n", encoding="utf-8")

    p0_mus = resolve_vfs_file(sroot, f"music/{parts[0]['map']}.dfscript", shared_root)
    if p0_mus is None:
        p0_mus = resolve_vfs_file(sroot, f"music/ef1_{parts[0]['id']}.dfscript", shared_root)
    if p0_mus is not None:
        out_mus = groot / "music" / f"{world_id}.dfscript"
        out_mus.parent.mkdir(parents=True, exist_ok=True)
        if p0_mus != out_mus:
            shutil.copy2(p0_mus, out_mus)

    pre_seen: set[str] = set()
    pre_lines: list[str] = []
    for p in parts:
        pp = resolve_vfs_file(sroot, f"precache/{p['map']}.dfscript", shared_root)
        if pp is None:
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
        out_pre.write_text("@version 1\n@kind script\n\n" + "\n".join(pre_lines) + "\n", encoding="utf-8")

    return out_scr


def build_external_redirects(groups: dict) -> dict[str, str]:
    """Map every retail part map name -> stitched world[$s<idx>_spawn] target."""
    redirects: dict[str, str] = {
        # Legacy intermission / cut-map transitions from retail campaign scripts
        "voy6": "s01e04_scavenger_ship",
        "voy9": "s01e05_borg_cube",
        "voy13": "s01e06_dreadnought",
        "m2l3-sfa": "uss_enterprise_e$s4_spawn",
        "m4l2a-attrexian_station": "s02e03_attrexian_station$s2_spawn",
        "m7l3-attrexian_colony": "s02e07_drull_ruins2",
        "m11l1b-drull_ruins3": "s02e09_romulan_finale$s4_spawn",
        "m6-deck1_bridge": "s02e05_enterprise_siege$s1_spawn",
        "m0-intro": "s01e09_borg_sphere",
        "ent-training_weap1": "uss_enterprise_e$s7_spawn",
        "ent-training_weap2": "uss_enterprise_e$s8_spawn",
        "ent-training_weap3": "uss_enterprise_e$s9_spawn",
        "ent-training_weap4": "uss_enterprise_e$s10_spawn",
    }
    for game in ("ef1", "ef2"):
        for grp in groups.get(game, []):
            wid = grp["id"]
            for idx, m in enumerate(grp.get("maps", [])):
                key = clean_map_key(m)
                redirects[key] = wid if idx == 0 else f"{wid}$s{idx}_spawn"
                if key == "_brig":
                    redirects["brig"] = redirects[key]
    return redirects


def audit_world_transitions(game: str, world_id: str, entities_path: Path, script_path: Path, groups: dict) -> list[str]:
    """Return list of unresolved intra-episode or inter-episode transition targets."""
    issues: list[str] = []
    known_worlds = {grp["id"].lower() for g in ("ef1", "ef2") for grp in groups.get(g, [])}
    known_worlds.update({"credits", "m12-end"})
    ext_redirects = build_external_redirects(groups)

    valid_markers: set[str] = set()
    if entities_path.is_file():
        ent_txt = entities_path.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'"targetname"\s+"(stitch_map_[^"]+)"', ent_txt):
            valid_markers.add(m.group(1).lower())
        for blk in re.findall(r"\{([^}]*)\}", ent_txt):
            if '"trigger_changelevel"' not in blk and '"target_level_change"' not in blk:
                continue
            mm = re.search(r'"map"\s+"([^"]*)"', blk)
            if not mm or not mm.group(1).strip():
                continue
            dest = mm.group(1).strip()
            base = clean_map_key(dest)
            marker = "stitch_map_" + stitch_map_id(base)
            if marker not in valid_markers and base not in known_worlds and base not in ext_redirects:
                issues.append(f"{game}/{world_id}: entity changelevel -> '{dest}' unresolved")

    if script_path.is_file():
        scr_txt = script_path.read_text(encoding="utf-8", errors="replace")
        for m in re.finditer(r'spawn\s*\(\s*"trigger_changelevel"[^;]*?"map"\s*,\s*"([^"]+)"', scr_txt):
            dest = m.group(1).strip()
            base = clean_map_key(dest)
            marker = "stitch_map_" + stitch_map_id(base)
            if marker not in valid_markers and base not in known_worlds and base not in ext_redirects:
                issues.append(f"{game}/{world_id}: script changelevel -> '{dest}' unresolved")

    return issues


def main() -> int:
    ap = argparse.ArgumentParser(description="STITCH-01 Morpheus script/cam/cin merger.")
    ap.add_argument("--data-root", required=True, type=Path)
    ap.add_argument("--game", required=True)
    ap.add_argument("--src-game", required=True)
    ap.add_argument("--world", required=True)
    ap.add_argument("--manifest", required=True, type=Path)
    ap.add_argument("--groups-json", type=Path, default=None)
    args = ap.parse_args()

    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    ext_redirects: dict[str, str] = {}
    groups: dict = {}
    if args.groups_json and args.groups_json.is_file():
        groups = json.loads(args.groups_json.read_text(encoding="utf-8"))
        ext_redirects = build_external_redirects(groups)

    out_scr = merge_world_scripts(args.game, args.src_game, args.world, manifest, args.data_root, ext_redirects)
    print(f"ef_stitch_scripts: wrote {out_scr}")
    if groups:
        ent_path = args.data_root / args.game / "level/src" / args.world / "entities.src"
        issues = audit_world_transitions(args.game, args.world, ent_path, out_scr, groups)
        for iss in issues:
            print(f"  TRANSITION WARN: {iss}", file=sys.stderr)
    return 0


if __name__ == "__main__":
    sys.exit(main())
