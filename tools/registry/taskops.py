#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# Written for DF3 Engine; adapted from DF1/DF2 Engine tools/registry/taskops.py.
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# See CREDITS.md for the provenance and the licences it carries.
# ===========================================================================

"""Registry edits on tasks/ (OPS-06): the batch JSON of regbatch.py, applied to task files.

Usage:
    taskops.py <batch.json> [--dry] [--tasks DIR]
    taskops.py --check [--tasks DIR]          the gate: every task file parses and agrees

batch.json: {"defaults": {column: value}, "ops": [
  {"op": "add", "prefix": "FND", <column>: value, ...}  next free number, archive/ counted; group/epic -> folder
  {"op": "note", "id": "X-01", "text": "29.11: ...", "blocker": "-"}   no "blocker" keeps it
  {"op": "done", "id": "X-01", "how": <done|dropped, in Russian as in regbatch>, "text": "29.11: ..."}
                                                                        -> archive/ (plain rename, git sees it)
  {"op": "set", "id": "X-01", <column or front matter key>: value}      ID never changes
]}. Columns are the registry's (task text, size, area, epic, group, the body labels): taskfmt.py.

All or nothing: every file is written to a temporary beside it and renamed at the end;
a file that changed after it was read (an edit from the taskmd panel) refuses the batch.
"""

import json
import os
import re
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import taskfmt as tf  # noqa: E402

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
NUM = re.compile(r"([A-Z][A-Z0-9]*)-(\d+)[a-z]?$")
FM_KEYS = {"title", "status", "effort", "phase", "tags", "dependencies", "priority", "type", "owner", "group",
           "touches", "context", "parent", "created_at", "verify", "pr", "external_id"}


def _fs(root, p):
    return os.path.join(root, *p.split("/"))


class Tree:
    def __init__(self, root):
        self.root, self.read, self.text = root, {}, {}
        if not os.path.isdir(root):
            raise SystemExit("taskops: no tasks directory at " + root)
        for sub in sorted(os.listdir(root)):
            d = os.path.join(root, sub)
            if not os.path.isdir(d) or sub.startswith("."):
                continue
            for name in sorted(os.listdir(d)):
                if name.endswith(".md"):
                    p = sub + "/" + name
                    with open(_fs(root, p), encoding="utf-8", newline="") as f:
                        self.read[p] = self.text[p] = f.read()

    def path_of(self, i):
        hits = [p for p in self.text if self.text[p] is not None and p.rsplit("/", 1)[-1] == i + ".md"]
        if len(hits) != 1:
            raise SystemExit("taskops: %s: %s" % (i, "not found" if not hits else "in two places: %s" % hits))
        return hits[0]

    def open_ids(self):
        return {p.rsplit("/", 1)[-1][:-3] for p, t in self.text.items()
                if t is not None and not p.startswith(tf.ARCHIVE + "/")}

    def move(self, p, sub):
        new = sub + "/" + p.rsplit("/", 1)[-1]
        if new != p:
            if self.text.get(new) is not None:
                raise SystemExit("taskops: %s exists" % new)
            self.text[new], self.text[p] = self.text[p], None
        return new


def deps_and_tags(tree, i, fm, body):
    # Open task IDs in Blocker become dependencies; text-only blockers stay in the
    # body label without flipping status to blocked (OPS-06, DF2 lesson 4).
    blk = tf.label_value(body, "\u0411\u043b\u043e\u043a\u0435\u0440")
    deps = sorted({d for d in tf.IDRE.findall(blk) if d in tree.open_ids() and d != i})
    fm = tf.put(fm, "dependencies", deps or None)
    tags = list(tf.get(fm, "tags") or [])
    want_owner = bool(tf.OWNER.search(blk))
    if want_owner and "owner" not in tags:
        tags.append("owner")
        fm = tf.put(fm, "tags", tags)
    elif not want_owner and "owner" in tags:
        tags = [t for t in tags if t != "owner"]
        fm = tf.put(fm, "tags", tags or None)
    return fm


def dated(text):
    return text if re.match(r"\d{1,2}\.\d{1,2}\b", text) else time.strftime("%d.%m: ") + text


def apply_set(tree, p, i, cols):
    fm, body = tf.split(tree.text[p])
    for c, v in cols.items():
        if c in ("ID", "id", "\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435", "\u0417\u0430\u043c\u0435\u0442\u043a\u0430"):
            raise SystemExit("taskops: set: %s not allowed (done / note)" % c)
        if c == "status" and v in ("completed", "cancelled"):
            raise SystemExit("taskops: set: closing goes through done")
        if c == "\u0417\u0430\u0434\u0430\u0447\u0430":
            body = tf.set_task_text(body, v)
        elif c == "\u0420\u0430\u0437\u043c.":
            fm = tf.put(fm, "effort", tf.EFFORT.get(v))
        elif c == "\u042d\u043f\u0438\u043a":
            fm = tf.put(fm, "phase", None if v in tf.EMPTY else v)
        elif c == "\u041e\u0431\u043b\u0430\u0441\u0442\u044c":
            # The area is the one tag besides the prefix and the partial/owner marks.
            pre = tf.prefix_tag(i)
            keep = [t for t in (tf.get(fm, "tags") or []) if t in (pre, "partial", "owner")]
            fm = tf.put(fm, "tags", keep[:1] + ([] if v in tf.EMPTY else [tf.tag_of(v)]) + keep[1:])
        elif c == "\u0413\u0440\u0443\u043f\u043f\u0430":
            pass  # moved below, once the text is final
        elif c in tf.LABELS:
            body = tf.set_label(body, c, v)
        elif c in FM_KEYS:
            fm = tf.put(fm, c, None if v in ("", None) else v)
        else:
            raise SystemExit("taskops: set: unknown column " + c)
        print("SET", i, c, "->", str(v)[:60])
    if "\u0411\u043b\u043e\u043a\u0435\u0440" in cols:
        fm = deps_and_tags(tree, i, fm, body)
    tree.text[p] = tf.join(fm, body)
    if "\u0413\u0440\u0443\u043f\u043f\u0430" in cols:
        p = tree.move(p, tf.GROUP.get(cols["\u0413\u0440\u0443\u043f\u043f\u0430"], "no-group"))
    return p


def run_ops(tree, batch):
    top, width = {}, {}
    for p in tree.text:
        m = NUM.match(os.path.basename(p)[:-3])
        if m:
            top[m[1]] = max(top.get(m[1], 0), int(m[2]))
            width[m[1]] = max(width.get(m[1], 0), len(m[2]))
    d = batch.get("defaults", {})
    for o in batch["ops"]:
        kind = o.get("op")
        if kind == "add":
            pre = o["prefix"]
            top[pre] = top.get(pre, 0) + 1
            i = "%s-%0*d" % (pre, max(width.get(pre, 2), 2), top[pre])
            v = {k: x for k, x in {**d, **o}.items() if k not in ("op", "prefix")}
            raw_st = str(v.get("\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435", "\u043e\u0442\u043a\u0440\u044b\u0442\u043e")).lower()
            st = tf.OPEN_STATUS.get(raw_st, "pending")
            tags = [tf.prefix_tag(i)]
            if v.get("\u041e\u0431\u043b\u0430\u0441\u0442\u044c") not in tf.EMPTY:
                t_area = tf.tag_of(v["\u041e\u0431\u043b\u0430\u0441\u0442\u044c"])
                if t_area not in tags:
                    tags.append(t_area)
            if raw_st == "\u0447\u0430\u0441\u0442\u0438\u0447\u043d\u043e":
                tags.append("partial")
            fm = ["id: " + tf.q(i), "title: " + tf.q(v.get("title") or tf.title_of(v.get("\u0417\u0430\u0434\u0430\u0447\u0430", "")) or i),
                  "status: " + st]
            if tf.EFFORT.get(v.get("\u0420\u0430\u0437\u043c.", "")):
                fm.append("effort: " + tf.EFFORT[v["\u0420\u0430\u0437\u043c."]])
            fm.append("tags: [%s]" % ", ".join(tf.q(t) for t in tags))
            if v.get("\u042d\u043f\u0438\u043a") not in tf.EMPTY:
                fm.append("phase: " + tf.q(v["\u042d\u043f\u0438\u043a"]))
            body = ["", tf.H_TASK, v.get("\u0417\u0430\u0434\u0430\u0447\u0430", "")]
            body += ["- **%s:** %s" % (k, v[k]) for k in tf.LABELS if v.get(k) not in tf.EMPTY]
            if v.get("\u0417\u0430\u043c\u0435\u0442\u043a\u0430") not in tf.EMPTY:
                body += ["", tf.H_NOTES, "- " + dated(v["\u0417\u0430\u043c\u0435\u0442\u043a\u0430"])]
            grp_key = v.get("\u0413\u0440\u0443\u043f\u043f\u0430") or v.get("\u042d\u043f\u0438\u043a") or ""
            p = tf.GROUP.get(grp_key, "no-group") + "/" + i + ".md"
            tree.text[p] = tf.join(deps_and_tags(tree, i, fm, body), body)
            print("ADD", i, "|", str(v.get("\u0417\u0430\u0434\u0430\u0447\u0430", ""))[:80])
        elif kind == "note":
            i = o["id"]
            p = tree.path_of(i)
            fm, body = tf.split(tree.text[p])
            body = tf.add_note(body, dated(o["text"]))
            if "blocker" in o:
                body = tf.set_label(body, "\u0411\u043b\u043e\u043a\u0435\u0440", o["blocker"])
                fm = deps_and_tags(tree, i, fm, body)
            tree.text[p] = tf.join(fm, body)
            print("NOTE", i, "B:", o.get("blocker", "(kept)"), "|", o["text"][:70])
        elif kind == "done":
            i, how = o["id"], o["how"]
            if how not in ("\u0441\u0434\u0435\u043b\u0430\u043d\u043e", "\u0441\u043d\u044f\u0442\u043e"):
                raise SystemExit("taskops: done: how is \u0441\u0434\u0435\u043b\u0430\u043d\u043e or \u0441\u043d\u044f\u0442\u043e, not " + how)
            p = tree.path_of(i)
            if p.startswith(tf.ARCHIVE + "/"):
                raise SystemExit("taskops: %s is closed already" % i)
            fm, body = tf.split(tree.text[p])
            st = tf.STATUS[how]
            fm = tf.put(tf.put(tf.put(fm, "status", st), "dependencies", None), "completed_at" if st == "completed"
                        else "cancelled_at", time.strftime("%Y-%m-%d"))
            tags = [t for t in (tf.get(fm, "tags") or []) if t not in ("partial", "owner")]
            fm = tf.put(fm, "tags", tags or None)
            body = tf.add_note(tf.set_label(body, "\u0411\u043b\u043e\u043a\u0435\u0440", "-"), dated(o["text"]))
            tree.text[p] = tf.join(fm, body)
            tree.move(p, tf.ARCHIVE)
            # taskmd skips archive/: a dependency on a closed task would be a dangling one.
            for q_, t in list(tree.text.items()):
                if t is None or q_.startswith(tf.ARCHIVE + "/"):
                    continue
                f2, b2 = tf.split(t)
                deps = tf.get(f2, "dependencies") or []
                if i in deps:
                    tree.text[q_] = tf.join(tf.put(f2, "dependencies", [x for x in deps if x != i] or None), b2)
            print("DONE", i, how, "|", o["text"][:70])
        elif kind == "set":
            i = o["id"]
            apply_set(tree, tree.path_of(i), i, {k: x for k, x in o.items() if k not in ("op", "id")})
        else:
            raise SystemExit("taskops: unknown op " + str(kind))


def check(tree):
    bad, ids, deps = [], {}, {}
    for p, t in sorted(tree.text.items()):
        if t is None:
            continue
        sub, name = p.split("/", 1) if "/" in p else ("", p)
        try:
            fm, _ = tf.split(t)
            f = {k: v for k, v, _ in tf.fields(fm)}
        except ValueError as e:
            bad.append("%s: %s" % (p, e))
            continue
        i = f.get("id", "")
        if not i or not f.get("title"):
            bad.append("%s: id and title are required" % p)
        if name != "%s.md" % i:
            bad.append("%s: file name is not id %r" % (p, i))
        if i in ids:
            bad.append("%s: id %s also in %s" % (p, i, ids[i]))
        ids[i] = p
        if sub not in tf.FOLDERS and sub != tf.ARCHIVE:
            bad.append("%s: unknown folder %s" % (p, sub))
        if sub == "no-group":
            bad.append("%s: unrouted folder no-group (use milestone m01..m08 or decisions)" % p)
        st = f.get("status", "pending")
        if st not in tf.STATUSES:
            bad.append("%s: status %r" % (p, st))
        if (sub == tf.ARCHIVE) != (st in ("completed", "cancelled")):
            bad.append("%s: status %s in %s" % (p, st, sub))
        if sub != tf.ARCHIVE and sub.startswith("m") and f.get("phase") and f.get("phase") != sub:
            bad.append("%s: phase %r does not match milestone folder %r" % (p, f.get("phase"), sub))
        if f.get("effort") and f["effort"] not in tf.EFFORTS:
            bad.append("%s: effort %r" % (p, f["effort"]))
        if sub != tf.ARCHIVE:
            deps[i] = f.get("dependencies") or []
    for i, ds in deps.items():
        for x in ds:
            if x not in deps:
                bad.append("%s: dependency %s is %s" % (ids[i], x, "closed" if x in ids else "not a task"))
    state = {}

    def cyc(i, path):
        if state.get(i) == 2 or i not in deps:
            return
        if state.get(i) == 1:
            bad.append("dependency cycle: " + " -> ".join(path + [i]))
            return
        state[i] = 1
        for x in deps[i]:
            cyc(x, path + [i])
        state[i] = 2

    for i in sorted(deps):
        cyc(i, [])
    return bad, len(ids), len(deps)


def commit(tree):
    tmps = []
    try:
        for p, t in tree.text.items():
            if t is not None and t != tree.read.get(p):
                full = _fs(tree.root, p)
                os.makedirs(os.path.dirname(full), exist_ok=True)
                tmp = os.path.join(os.path.dirname(full), ".%s.taskops-tmp" % p.rsplit("/", 1)[-1])
                with open(tmp, "w", encoding="utf-8", newline="\n") as f:
                    f.write(t)
                tmps.append((tmp, full))
        for p, t in tree.read.items():
            with open(_fs(tree.root, p), encoding="utf-8", newline="") as f:
                if f.read() != t:
                    raise SystemExit("taskops: REFUSED: %s changed after it was read (panel edit?); nothing written" % p)
        for p in tree.text:
            if p not in tree.read and os.path.exists(_fs(tree.root, p)):
                raise SystemExit("taskops: REFUSED: %s appeared after the read; nothing written" % p)
    except BaseException:
        for tmp, _ in tmps:
            if os.path.exists(tmp):
                os.unlink(tmp)
        raise
    try:
        for tmp, full in tmps:
            os.replace(tmp, full)
    except OSError as e:
        for tmp, _ in tmps:
            if os.path.exists(tmp):
                try:
                    os.unlink(tmp)
                except OSError:
                    pass
        raise SystemExit("taskops: replace failed on %s (%s); remaining temporaries cleaned" % (full, e))
    for p, t in tree.text.items():
        if t is None and p in tree.read:
            os.unlink(_fs(tree.root, p))
    return len(tmps)


def main(argv):
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            try:
                stream.reconfigure(encoding="utf-8", errors="replace")
            except OSError:
                pass
    root = os.path.join(ROOT, "tasks")
    do_check = False
    dry = False
    positional = []
    idx = 0
    while idx < len(argv):
        arg = argv[idx]
        if arg == "--tasks":
            if idx + 1 >= len(argv):
                raise SystemExit("taskops: --tasks requires a directory argument")
            root = argv[idx + 1]
            idx += 2
        elif arg == "--check":
            do_check = True
            idx += 1
        elif arg == "--dry":
            dry = True
            idx += 1
        elif arg.startswith("-"):
            raise SystemExit("taskops: unknown flag " + arg)
        else:
            positional.append(arg)
            idx += 1
    tree = Tree(root)
    if do_check:
        bad, n, n_open = check(tree)
        for b in bad:
            print("taskops:", b)
        print("taskops: %d tasks (%d open), %d problems" % (n, n_open, len(bad)))
        return 1 if bad else 0
    if not positional:
        raise SystemExit("taskops: missing <batch.json> (or pass --check)")
    with open(positional[0], encoding="utf-8") as f:
        batch = json.load(f)
    run_ops(tree, batch)
    bad = check(tree)[0]
    if bad:
        for b in bad:
            print("taskops:", b)
        raise SystemExit("taskops: REFUSED: the batch leaves the tree invalid; nothing written")
    if dry:
        print("DRY: nothing written")
        return 0
    print("SAVED", len(batch["ops"]), "ops,", commit(tree), "files")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
