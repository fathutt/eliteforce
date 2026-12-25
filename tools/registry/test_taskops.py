#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# Written for DF3 Engine; adapted from DF1/DF2 Engine tools/registry/test_taskops.py.
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# See CREDITS.md for the provenance and the licences it carries.
# ===========================================================================

"""taskops.py on a tasks/ tree the test writes itself (OPS-06): add, note, done, set,
DF3 sub-letter IDs (MAP-01a, PBR-22b), non-ID blocker handling, the refusal on a file
edited after the read, all-or-nothing, and the --check gate."""

import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import taskfmt as tf  # noqa: E402
import taskops  # noqa: E402

TOOL = os.path.join(HERE, "taskops.py")
FAIL = []


def expect(cond, what):
    if not cond:
        FAIL.append(what)
        print("FAIL:", what)


def task(i, status="pending", extra=(), body_extra=()):
    fm = [
        "id: " + tf.q(i),
        "title: " + tf.q("\u0421\u0434\u0435\u043b\u0430\u0442\u044c \u0437\u0430\u0434\u0430\u0447\u0443 " + i + " \u0446\u0435\u043b\u0438\u043a\u043e\u043c"),
        "status: " + status,
        'tags: ["%s"]' % tf.prefix_tag(i),
    ] + list(extra)
    body = [
        "", "## \u0417\u0430\u0434\u0430\u0447\u0430",
        "\u0421\u0434\u0435\u043b\u0430\u0442\u044c \u0437\u0430\u0434\u0430\u0447\u0443 " + i + " \u0446\u0435\u043b\u0438\u043a\u043e\u043c. \u041f\u043e\u0434\u0440\u043e\u0431\u043d\u043e\u0441\u0442\u0438.",
    ] + list(body_extra) + [
        "", "## \u0417\u0430\u043c\u0435\u0442\u043a\u0438", "- 01.11: \u043f\u0435\u0440\u0432\u0430\u044f",
        "", "## \u041a\u0430\u0440\u0442\u043e\u0447\u043a\u0430", "", "# " + i, "## \u0417\u0430\u043c\u0435\u0442\u043a\u0438", "- \u0447\u0443\u0436\u043e\u0435",
    ]
    return tf.join(fm, body)


def make(root):
    files = {
        "m01-poc-bsp/X-02.md": task("X-02"),
        "m01-poc-bsp/MAP-01a.md": task("MAP-01a"),
        "m01-poc-bsp/X-03.md": task("X-03", "pending", body_extra=["- **\u0411\u043b\u043e\u043a\u0435\u0440:** \u0436\u0434\u0451\u043c \u0440\u0435\u0442\u0435\u0439\u043b"]),
        "m01-poc-bsp/X-04.md": task("X-04", extra=['dependencies: ["MAP-01a", "X-03"]'],
                                     body_extra=["- **\u0411\u043b\u043e\u043a\u0435\u0440:** X-03, MAP-01a"]),
        "archive/X-05.md": task("X-05", "completed", extra=["completed_at: 2026-11-01"]),
    }
    for p, t in files.items():
        os.makedirs(os.path.join(root, os.path.dirname(p)), exist_ok=True)
        with open(os.path.join(root, p), "w", encoding="utf-8", newline="\n") as f:
            f.write(t)


def snapshot(root):
    out = {}
    for d, _, names in os.walk(root):
        for n in names:
            with open(os.path.join(d, n), encoding="utf-8") as f:
                out[os.path.relpath(os.path.join(d, n), root)] = f.read()
    return out


def run(root, ops, *flags):
    b = os.path.join(root, "..", "batch.json")
    with open(b, "w", encoding="utf-8") as f:
        json.dump({"ops": ops}, f, ensure_ascii=False)
    env = dict(os.environ)
    env["PYTHONUTF8"] = "1"
    return subprocess.run([sys.executable, TOOL, b, "--tasks", root] + list(flags),
                          capture_output=True, text=True, encoding="utf-8", env=env)


def read(root, p):
    with open(os.path.join(root, p), encoding="utf-8") as f:
        return tf.split(f.read())


def main():
    long = "\u0421\u0434\u0435\u043b\u0430\u0442\u044c " + "\u043e\u0447\u0435\u043d\u044c " * 20 + "\u0434\u043b\u0438\u043d\u043d\u043e\u0435"
    expect(tf.title_of("\u0417\u0430\u043c\u0435\u0440: \u0434\u0435\u0440\u0436\u0438\u0442\u0441\u044f \u043b\u0438 \u0432\u0438\u0434\u0438\u043c\u043e\u0441\u0442\u044c \u043d\u0430 \u043f\u0440\u043e\u0445\u043e\u0434\u0430\u0445") == "\u0417\u0430\u043c\u0435\u0440: \u0434\u0435\u0440\u0436\u0438\u0442\u0441\u044f \u043b\u0438 \u0432\u0438\u0434\u0438\u043c\u043e\u0441\u0442\u044c \u043d\u0430 \u043f\u0440\u043e\u0445\u043e\u0434\u0430\u0445",
           "title: a separator before 25 characters is not a cut")
    expect(tf.title_of("\u0421\u0436\u0430\u0442\u0438\u0435 \u0442\u0435\u043a\u0441\u0442\u0443\u0440 BC (BC7 sRGB: \u043f\u043e\u0434\u0440\u043e\u0431\u043d\u043e) \u0434\u043b\u044f \u0432\u0441\u0435\u0445. \u0412\u0442\u043e\u0440\u043e\u0435") ==
           "\u0421\u0436\u0430\u0442\u0438\u0435 \u0442\u0435\u043a\u0441\u0442\u0443\u0440 BC (BC7 sRGB: \u043f\u043e\u0434\u0440\u043e\u0431\u043d\u043e) \u0434\u043b\u044f \u0432\u0441\u0435\u0445", "title: no cut inside brackets")
    expect(len(tf.title_of(long)) <= 80 and not tf.title_of(long).endswith("\u043e\u0447"), "title: at most 80, word boundary")
    expect(set(tf.IDRE.findall("FND-18, MAP-01a, PBR-22b, BEN-111")) == {"FND-18", "MAP-01a", "PBR-22b", "BEN-111"},
           "IDRE: matches DF3 standard and sub-letter IDs")

    with tempfile.TemporaryDirectory() as tmp:
        root = os.path.join(tmp, "tasks")
        make(root)
        expect(taskops.main(["--check", "--tasks", root]) == 0, "check: the hand-made tree is valid")

        r = run(root, [{"op": "add", "prefix": "X", "\u0417\u0430\u0434\u0430\u0447\u0430": "\u041d\u043e\u0432\u0430\u044f \u0437\u0430\u0434\u0430\u0447\u0430 \u043f\u0440\u043e \u0447\u0442\u043e-\u0442\u043e \u0431\u043e\u043b\u044c\u0448\u043e\u0435: \u0434\u0435\u0442\u0430\u043b\u0438",
                        "\u0413\u0440\u0443\u043f\u043f\u0430": "m05-ef2-campaign", "\u042d\u043f\u0438\u043a": "m05-ef2-campaign", "\u0420\u0430\u0437\u043c.": "M", "\u0411\u043b\u043e\u043a\u0435\u0440": "X-04, MAP-01a"}])
        expect(r.returncode == 0, "add runs: " + r.stdout + r.stderr)
        fm, body = read(root, "m05-ef2-campaign/X-06.md")
        expect(tf.get(fm, "title") == "\u041d\u043e\u0432\u0430\u044f \u0437\u0430\u0434\u0430\u0447\u0430 \u043f\u0440\u043e \u0447\u0442\u043e-\u0442\u043e \u0431\u043e\u043b\u044c\u0448\u043e\u0435", "add: title cut")
        expect(tf.get(fm, "effort") == "m" and tf.get(fm, "dependencies") == ["MAP-01a", "X-04"], "add: effort, dependencies")

        # Non-ID blocker keeps status pending and adds owner tag when owner word is present.
        r = run(root, [{"op": "note", "id": "X-03", "text": "29.11: \u0436\u0434\u0451\u0442", "blocker": "\u0441\u043b\u043e\u0432\u043e \u0432\u043b\u0430\u0434\u0435\u043b\u044c\u0446\u0430"}])
        fm, body = read(root, "m01-poc-bsp/X-03.md")
        expect(tf.get(fm, "status") == "pending" and "owner" in (tf.get(fm, "tags") or []),
               "note: text blocker stays pending and tags owner")
        expect(body.index("- 29.11: \u0436\u0434\u0451\u0442") < body.index("## \u041a\u0430\u0440\u0442\u043e\u0447\u043a\u0430") and body.count("- \u0447\u0443\u0436\u043e\u0435") == 1,
               "note: lands in the notes, not in the card")

        r = run(root, [{"op": "done", "id": "X-04", "how": "\u0441\u0434\u0435\u043b\u0430\u043d\u043e", "text": "29.11: \u0441\u0434\u0435\u043b\u0430\u043d\u043e abc1234"}])
        expect(r.returncode == 0 and not os.path.exists(os.path.join(root, "m01-poc-bsp/X-04.md")),
               "done: the file leaves its group")
        fm, body = read(root, "archive/X-04.md")
        expect(tf.get(fm, "status") == "completed" and tf.get(fm, "completed_at") and
               tf.label_at(body, "\u0411\u043b\u043e\u043a\u0435\u0440") < 0, "done: completed, dated, blocker cleared")
        expect(tf.get(read(root, "m05-ef2-campaign/X-06.md")[0], "dependencies") == ["MAP-01a"],
               "done: dependants lose the closed task and keep remaining open ones")
        expect(taskops.main(["--check", "--tasks", root]) == 0, "check: valid after done")

        r = run(root, [{"op": "set", "id": "X-03", "\u0413\u0440\u0443\u043f\u043f\u0430": "m08-light-release", "\u0420\u0430\u0437\u043c.": "XS", "title": "\u0421\u0434\u0435\u043b\u0430\u0442\u044c \u043d\u043e\u0432\u043e\u0435"}])
        fm, _ = read(root, "m08-light-release/X-03.md")
        expect(tf.get(fm, "effort") == "xs" and tf.get(fm, "title") == "\u0421\u0434\u0435\u043b\u0430\u0442\u044c \u043d\u043e\u0432\u043e\u0435", "set: moves and sets")

        before = snapshot(root)
        r = run(root, [{"op": "note", "id": "X-03", "text": "29.11: a"}, {"op": "note", "id": "X-99", "text": "b"}])
        expect(r.returncode != 0 and snapshot(root) == before, "all or nothing: a bad op writes nothing")
        r = run(root, [{"op": "set", "id": "X-03", "ID": "X-07"}])
        expect(r.returncode != 0 and snapshot(root) == before, "set: the ID never changes")

        tree = taskops.Tree(root)
        expect(all("/" in k and "\\" not in k for k in tree.text), "tree keys use POSIX slash on every OS")
        taskops.run_ops(tree, {"ops": [{"op": "note", "id": "X-03", "text": "29.11: c"},
                                       {"op": "note", "id": "X-06", "text": "29.11: d"}]})
        p = os.path.join(root, "m05-ef2-campaign/X-06.md")
        with open(p, "a", encoding="utf-8") as f:
            f.write("- panel\n")
        after_panel = snapshot(root)
        try:
            taskops.commit(tree)
            expect(False, "a file edited after the read refuses the batch")
        except SystemExit as e:
            expect("X-06.md" in str(e), "the refusal names the file")
        expect(snapshot(root) == after_panel, "the refused batch wrote nothing, left no temporaries")

        with open(os.path.join(root, "m08-light-release/X-08.md"), "w", encoding="utf-8") as f:
            f.write(task("X-03", extra=['dependencies: ["X-05"]']))
        expect(taskops.main(["--check", "--tasks", root]) == 1, "check: a duplicate id and a closed dependency")
        os.unlink(os.path.join(root, "m08-light-release/X-08.md"))

        # OPS-07: CRLF task file parses and accepts note without crashing or mixing line endings.
        crlf_path = os.path.join(root, "m01-poc-bsp/X-02.md")
        with open(crlf_path, "r", encoding="utf-8", newline="") as f:
            orig_x02 = f.read()
        with open(crlf_path, "w", encoding="utf-8", newline="") as f:
            f.write(orig_x02.replace("\n", "\r\n"))
        r = run(root, [{"op": "note", "id": "X-02", "text": "02.12: crlf check"}])
        expect(r.returncode == 0, "crlf: note succeeds on CRLF file: " + r.stdout + r.stderr)
        with open(crlf_path, "r", encoding="utf-8", newline="") as f:
            saved_x02 = f.read()
        expect("\r" not in saved_x02 and "02.12: crlf check" in saved_x02,
               "crlf: written back normalized to LF with note intact")

        # OPS-07: sub-letter highest ID (MAP-01a) counts toward next free number (MAP-02, not MAP-01).
        r = run(root, [{"op": "add", "prefix": "MAP",
                        "\u0417\u0430\u0434\u0430\u0447\u0430": "\u041f\u0440\u043e\u0432\u0435\u0440\u0438\u0442\u044c \u0441\u0443\u0431-\u043b\u0438\u0442\u0435\u0440\u043d\u044b\u0435 ID \u0432 \u0440\u0435\u0435\u0441\u0442\u0440\u0435",
                        "\u0413\u0440\u0443\u043f\u043f\u0430": "m01-poc-bsp"}])
        expect(r.returncode == 0 and os.path.exists(os.path.join(root, "m01-poc-bsp/MAP-02.md")),
               "sub-letter NUM: add MAP after MAP-01a creates MAP-02: " + r.stdout + r.stderr)

        # OPS-07: CLI flags may precede the batch JSON path (--tasks DIR --dry batch.json).
        b_cli = os.path.join(root, "..", "batch_cli.json")
        with open(b_cli, "w", encoding="utf-8") as f:
            json.dump({"ops": [{"op": "note", "id": "X-02", "text": "02.12: dry cli"}]}, f)
        env = dict(os.environ)
        env["PYTHONUTF8"] = "1"
        r = subprocess.run([sys.executable, TOOL, "--tasks", root, "--dry", b_cli],
                           capture_output=True, text=True, encoding="utf-8", env=env)
        expect(r.returncode == 0 and "DRY:" in r.stdout,
               "cli order: --tasks DIR --dry batch.json works: " + r.stdout + r.stderr)

    print("test_taskops: %d failures" % len(FAIL))
    return 1 if FAIL else 0


if __name__ == "__main__":
    sys.exit(main())
