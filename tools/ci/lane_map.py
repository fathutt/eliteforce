#!/usr/bin/env python3
"""Which lanes a change can reach, measured rather than listed (BENCH-TIME rule 3)."""

import json
import os
import re
import struct
import subprocess

CORE = ["smoke", "smokejo"]
EVERY_LANE_PREFIXES = (
    "tools/verify/", "tools/ci/local.sh", "tools/ci/lane_queue.py", "tools/ci/lane_map.py",
    "CMakeLists.txt", "cmake/", "third_party/", "src/CMakeLists.txt", "assets/shaders/",
    "tools/shadergen/", "tools/skygen/",
)
LANE_INPUT_PREFIXES = ("tools/ci/win_cross.sh",)
LANE_INPUT_MAP = (
    ("tools/verify/goldens/", ["smokereference"]),
    ("tools/verify/smoke_reference.sh", ["smokereference"]),
    ("tools/verify/png_compare.py", ["smokereference"]),
    ("tools/verify/smoke_retailfree.sh", ["smokeretailfree"]),
    ("tools/ci/win_cross.sh", ["windows"]),
)
NO_LANE_PREFIXES = ("docs/", "tests/", "tasks/", ".taskmd.yaml",
                    "tools/ci/check_", "tools/ci/bench_lock.sh",
                    "tools/ci/margins.py", "tools/ci/seed_deps.py",
                    "tools/migrate/", "tools/convert/", "tools/registry/",
                    "tools/package/", "tools/fontgen/", "tools/texgen/",
                    "tools/watergen/", "tools/iconsgen/", "tools/ui/", "tools/audit/", "tools/winsymbol/",
                    ".github/", "README", "CREDITS",
                    "LICENSE", "COPYING")
HEADER_EXT = (".h", ".hpp", ".hh", ".inl")
TAG_FUNCTION = 0x01000000
TAG_ARCS = 0x01a10000


# ---- gcc >= 12 coverage files -------------------------------------------------------------------

def _string(b, pos):
    n = struct.unpack_from("<I", b, pos)[0]
    pos += 4
    return b[pos:pos + n].split(b"\0", 1)[0].decode("utf-8", "replace"), pos + n


def gcno_functions(path):
    """{ident: (file, first line, last line)} of one object's notes file."""
    b = open(path, "rb").read()
    if len(b) < 20 or struct.unpack_from("<I", b, 0)[0] != 0x67636E6F:
        return {}
    pos = 16
    _cwd, pos = _string(b, pos)
    pos += 4
    out = {}
    while pos + 8 <= len(b):
        tag, length = struct.unpack_from("<Ii", b, pos)
        pos += 8
        if tag == TAG_FUNCTION and length > 0:
            p = pos
            ident = struct.unpack_from("<I", b, p)[0]
            p += 12
            _name, p = _string(b, p)
            p += 4
            fname, p = _string(b, p)
            first, _c, last, _e = struct.unpack_from("<4I", b, p)
            out[ident] = (fname, first, last)
        pos += max(length, 0)
    return out


def gcda_executed(path):
    """The idents of the functions of one object that ran at least once."""
    b = open(path, "rb").read()
    if len(b) < 16 or struct.unpack_from("<I", b, 0)[0] != 0x67636461:
        return set()
    pos, ident, out = 16, None, set()
    while pos + 8 <= len(b):
        tag, length = struct.unpack_from("<Ii", b, pos)
        pos += 8
        if length < 0:  # counters all zero, compressed away
            continue
        if tag == TAG_FUNCTION:
            ident = struct.unpack_from("<I", b, pos)[0] if length >= 4 else None
        elif tag == TAG_ARCS and ident is not None:
            for i in range(0, length, 8):
                if struct.unpack_from("<Q", b, pos + i)[0]:
                    out.add(ident)
                    break
        pos += length
    return out


# ---- making the map -----------------------------------------------------------------------------

def _repo_rel(path, repo, build):
    """A path the engine touched, as the repository names it, or None.

    Source paths come out of the .gcno as the compiler saw them, under the
    checkout. Data comes from the open log, from a run directory the bench
    made and has deleted since: base/ there is the build's base/ plus the
    lane's own fixtures, so a file under base/ is the repository's when
    assets/ has the same path, and the bench's own otherwise.
    """
    path = os.path.normpath(path)
    if path.startswith(repo + os.sep):
        return os.path.relpath(path, repo)
    for marker, root_dir in (
        (os.sep + "assets" + os.sep, "assets"),
        (os.sep + "data" + os.sep, "games"),
    ):
        if marker in path:
            rest = path.rsplit(marker, 1)[1]
            if os.path.isfile(os.path.join(repo, root_dir, rest)):
                return root_dir + "/" + rest.replace(os.sep, "/")
    return None


def build_map(lanes, cov_root, repo, build, out_path):
    """Read every lane's coverage and open-log under cov_root and write the map."""
    repo, build = os.path.normpath(repo), os.path.normpath(build)
    notes_cache, table, index, per_lane = {}, [], {}, {}
    for lane in lanes:
        top = os.path.join(cov_root, lane)
        ran, opened = set(), set()
        for dp, _dirs, files in os.walk(top):
            for f in files:
                if not f.endswith(".gcda"):
                    continue
                gcda = os.path.join(dp, f)
                gcno = "/" + os.path.relpath(gcda, top)[:-5] + ".gcno"
                if gcno not in notes_cache:
                    notes_cache[gcno] = gcno_functions(gcno) if os.path.isfile(gcno) else {}
                notes = notes_cache[gcno]
                for ident in gcda_executed(gcda):
                    if ident not in notes:
                        continue
                    fname, first, last = notes[ident]
                    rel = _repo_rel(fname, repo, build)
                    if not rel:
                        continue
                    key = (rel, first, last)
                    if key not in index:
                        index[key] = len(table)
                        table.append(list(key))
                    ran.add(index[key])
        log = os.path.join(top, "opened.txt")
        if os.path.isfile(log):
            with open(log, encoding="utf-8", errors="replace") as f:
                for line in f:
                    rel = _repo_rel(line.rstrip("\n"), repo, build)
                    if rel:
                        opened.add(rel)
        per_lane[lane] = {"f": sorted(ran), "d": sorted(opened)}
    # Every function of every object the binary carries goes in the table, run or not: a change to a
    # function no lane runs must read as "no lane runs this", not fall back to the whole file.
    for notes in notes_cache.values():
        for fname, first, last in notes.values():
            rel = _repo_rel(fname, repo, build)
            if rel and (rel, first, last) not in index:
                index[(rel, first, last)] = len(table)
                table.append([rel, first, last])
    head = lambda d: subprocess.run(["git", "-C", d, "rev-parse", "HEAD"], capture_output=True, text=True,
                                    check=False).stdout.strip()
    doc = {"commit": head(repo), "data_commit": head(os.path.join(repo, "data")) if
           os.path.isdir(os.path.join(repo, "data", ".git")) else "",
           "functions": table, "lanes": per_lane}
    with open(out_path + ".new", "w", encoding="utf-8") as f:
        json.dump(doc, f, separators=(",", ":"))
    os.replace(out_path + ".new", out_path)
    return doc


# ---- reading a change against it ---------------------------------------------------------------

HUNK_RE = re.compile(r"^@@ -(\d+)(?:,(\d+))? \+\d+(?:,\d+)? @@")


def _diff(repo_dir, base, prefix):
    """{path: [(first, last) old-side lines, ...]} of everything that differs from base, the working
    tree included; a new file maps to None."""
    out = {}
    if not base:
        return out
    # A submodule counts when its commit moves, not when its checkout is dirty: DF2's SDL_mixer was
    # dirty for weeks, and counting that would select every lane on every commit.
    res = subprocess.run(["git", "-C", repo_dir, "diff", "-U0", "--no-color", "--no-ext-diff",
                          "--ignore-submodules=dirty", base],
                         capture_output=True, text=True, check=False)
    if res.returncode != 0:
        raise SystemExit("lane_map: git diff against %r failed in %s: %s"
                         % (base, repo_dir, res.stderr.strip()))
    cur = None
    for line in res.stdout.splitlines():
        if line.startswith("diff --git "):
            cur = None
        elif line.startswith("--- "):
            old = line[4:]
            cur = None if old == "/dev/null" else old[2:]
            new_file = old == "/dev/null"
        elif line.startswith("+++ "):
            path = line[4:]
            if new_file and path != "/dev/null":
                out[prefix + path[2:]] = None
                cur = None
            elif cur:
                out.setdefault(prefix + cur, [])
        elif cur and line.startswith("@@"):
            m = HUNK_RE.match(line)
            if m:
                first, count = int(m.group(1)), int(m.group(2) or "1")
                # A pure insertion sits after line `first`: both neighbours count.
                last = first + count - 1 if count else first + 1
                out[prefix + cur].append((first, last))
    res = subprocess.run(["git", "-C", repo_dir, "ls-files", "--others", "--exclude-standard"],
                         capture_output=True, text=True, check=False)
    if res.returncode != 0:
        raise SystemExit("lane_map: git ls-files failed in %s: %s"
                         % (repo_dir, res.stderr.strip()))
    for path in res.stdout.split():
        out[prefix + path] = None
    return out


def affected(doc, repo, all_lanes, base=None):
    """(sorted lanes, [(reason, lanes)]) for the change from the map's commits to the working tree."""
    lanes_all = set(all_lanes)
    reasons = []
    chosen = set(l for l in CORE if l in lanes_all)
    reasons.append(("core", sorted(chosen)))

    table = doc["functions"]
    by_file = {}
    for i, (f, first, last) in enumerate(table):
        by_file.setdefault(f, []).append((first, last, i))
    ran_by = {}
    opened_by = {}
    for lane, fp in doc["lanes"].items():
        for i in fp["f"]:
            ran_by.setdefault(i, set()).add(lane)
        for p in fp["d"]:
            opened_by.setdefault(p, set()).add(lane)

    changes = _diff(repo, base or doc["commit"], "")
    if doc.get("data_commit") and os.path.isdir(os.path.join(repo, "data", ".git")):
        changes.update(_diff(os.path.join(repo, "data"), doc["data_commit"], "data/"))

    for path, hunks in sorted(changes.items()):
        if path.startswith("data/.git"):
            continue
        if False:  # DF2 reads its goldens file here; DF3 has none
            res = subprocess.run(["git", "-C", repo, "diff", "-U0", base or doc["commit"], "--", path],
                                 capture_output=True, text=True, check=False)
            named = set(re.findall(r"^[-+]\w+ (\S+) ", res.stdout, re.M)) & lanes_all
            reasons.append((path + " (its changed lines)", sorted(named)))
            chosen |= named
            continue
        mapped_input = next((ls for pfx, ls in LANE_INPUT_MAP if path.startswith(pfx)), None)
        if mapped_input is not None:
            hit = set(l for l in mapped_input if l in lanes_all)
            reasons.append((path + " (lane input)", sorted(hit)))
            chosen |= hit
            continue
        if path.startswith(EVERY_LANE_PREFIXES):
            reasons.append((path + " (the bench or the build)", ["EVERY LANE"]))
            chosen |= lanes_all
            continue
        if (path.startswith(NO_LANE_PREFIXES)
                or (path.startswith("tools/ci/") and path.endswith("_baseline.txt"))) \
                and not path.startswith(LANE_INPUT_PREFIXES):
            reasons.append((path + " (no lane reads it)", []))
            continue
        if path in by_file:
            spans = by_file[path]
            if hunks is None:
                hit = set().union(*(ran_by.get(i, set()) for _a, _b, i in spans))
                reasons.append((path + " (whole file)", sorted(hit)))
                chosen |= hit
                continue
            hit, outside, unrun = set(), False, False
            for first, last in hunks:
                inside = [i for a, b, i in spans if a <= last and first <= b]
                if not inside:
                    outside = True
                lanes_here = set().union(*(ran_by.get(i, set()) for i in inside)) if inside else set()
                if inside and not lanes_here:
                    unrun = True
                hit |= lanes_here
            if outside:
                if path.endswith(HEADER_EXT):
                    reasons.append((path + " (a header, outside any function)", ["EVERY LANE"]))
                    chosen |= lanes_all
                    continue
                hit |= set().union(*(ran_by.get(i, set()) for _a, _b, i in spans))
            label = " (lines outside a function: the file)" if outside else " (functions)"
            if unrun:
                label += " -- and a changed function NO lane runs"
            reasons.append((path + label, sorted(hit)))
            chosen |= hit
            continue
        if path in opened_by:
            reasons.append((path + " (opened)", sorted(opened_by[path])))
            chosen |= opened_by[path]
            continue
        if path.startswith("src/") or path.endswith(HEADER_EXT + (".cpp", ".c")):
            reasons.append((path + " (code the map has never seen)", ["EVERY LANE"]))
            chosen |= lanes_all
            continue
        folder = os.path.dirname(path) + "/"
        near = set().union(*(ls for p, ls in opened_by.items() if p.startswith(folder))) if folder != "/" else set()
        if near:
            reasons.append((path + " (new; lanes that opened its directory)", sorted(near)))
            chosen |= near
        else:
            reasons.append((path + " (nothing known about it)", ["EVERY LANE"]))
            chosen |= lanes_all
    return sorted(chosen & lanes_all), reasons
