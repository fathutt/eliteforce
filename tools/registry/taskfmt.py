#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# Written for DF3 Engine; adapted from DF1/DF2 Engine tools/registry/taskfmt.py.
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# See CREDITS.md for the provenance and the licences it carries.
# ===========================================================================

"""The task file of tasks/ (OPS-06): one markdown file per registry row, taskmd format.

Shared by xlsx_to_taskmd.py (the one-time move out of DF3-Backlog.xlsx) and
taskops.py (every edit after it). Front matter is parsed by hand, not by
PyYAML: CI has no PyYAML, and the subset taskmd writes is small. Russian literals
are escaped as \\uXXXX: check_ascii keeps .py files ASCII-only.
"""

import json
import re

# Folders from the approved DF3 gates plan (01.12.2026, DF3-Gates-Plan-2026-12-01.md).
# Both canonical gate folder names and Russian labels map to the folder name.
GROUP = {
    "0-opora": "0-opora",
    "1-gate-a": "1-gate-a",
    "2-gate-b": "2-gate-b",
    "3-gate-c": "3-gate-c",
    "4-pilot": "4-pilot",
    "5-parallel": "5-parallel",
    "6-after-pilot": "6-after-pilot",
    "\u041e\u043f\u043e\u0440\u0430": "0-opora",
    "\u0412\u043e\u0440\u043e\u0442\u0430 A": "1-gate-a",
    "\u0424\u043e\u0440\u043c\u0430\u0442\u044b": "1-gate-a",
    "\u0412\u043e\u0440\u043e\u0442\u0430 B": "2-gate-b",
    "\u041a\u043e\u043d\u0432\u0435\u0439\u0435\u0440": "2-gate-b",
    "\u041f\u0430\u0439\u043f\u043b\u0430\u0439\u043d": "2-gate-b",
    "\u0412\u043e\u0440\u043e\u0442\u0430 C": "3-gate-c",
    "\u0420\u0435\u043d\u0434\u0435\u0440": "3-gate-c",
    "\u041f\u0438\u043b\u043e\u0442": "4-pilot",
    "\u041f\u0430\u0440\u0430\u043b\u043b\u0435\u043b\u044c\u043d\u043e": "5-parallel",
    "\u041f\u043e\u0441\u043b\u0435 \u043f\u0438\u043b\u043e\u0442\u0430": "6-after-pilot",
}
FOLDERS = set(GROUP.values()) | {"no-group"}
ARCHIVE = "archive"

OPEN_STATUS = {
    "\u043e\u0442\u043a\u0440\u044b\u0442\u043e": "pending",
    "\u043e\u0442\u043a\u0440\u044b\u0442\u0430": "pending",
    "\u0432 \u0440\u0430\u0431\u043e\u0442\u0435": "in-progress",
    "\u0447\u0430\u0441\u0442\u0438\u0447\u043d\u043e": "in-progress",
}
CLOSED_STATUS = {
    "\u0441\u0434\u0435\u043b\u0430\u043d\u043e": "completed",
    "\u0437\u0430\u043a\u0440\u044b\u0442\u043e": "completed",
    "\u043f\u0440\u0438\u043d\u044f\u0442\u043e": "completed",
    "\u0437\u0430\u043a\u0440\u044b\u0442": "completed",
    "\u0440\u0435\u0448\u0435\u043d\u043e": "completed",
    "\u0441\u043f\u0440\u0430\u0432\u043a\u0430": "completed",
    "\u0441\u043d\u044f\u0442\u043e": "cancelled",
    "\u0441\u043d\u044f\u0442": "cancelled",
}
STATUS = {**OPEN_STATUS, **CLOSED_STATUS}
STATUSES = {"pending", "in-progress", "in-review", "completed", "blocked", "cancelled"}
EFFORT = {"XS": "xs", "S": "s", "M": "m", "L": "l", "XL": "xl"}
EFFORTS = set(EFFORT.values())  # the vocabulary of .taskmd.yaml

# Body label lines, in this order; scripts find them by these exact names.
L_XLSX_STATUS = "\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435 (xlsx)"
LABELS = (
    "\u00a7",
    "\u0411\u043b\u043e\u043a\u0435\u0440",
    "\u0418\u0441\u0442\u043e\u0447\u043d\u0438\u043a",
    "\u0424\u0430\u0439\u043b",
    "\u041f\u0430\u0447\u043a\u0430/\u043d\u0430\u0445\u043e\u0434\u043a\u0430",
    "\u0418\u0441\u0442\u043e\u0447\u043d\u0438\u043a \u043a\u043e\u0434\u0430",
    "\u042d\u043f\u0438\u043a: \u0440\u0430\u0437\u0431\u043e\u0440",
    L_XLSX_STATUS,
)
H_TASK, H_NOTES, H_CARD = "## \u0417\u0430\u0434\u0430\u0447\u0430", "## \u0417\u0430\u043c\u0435\u0442\u043a\u0438", "## \u041a\u0430\u0440\u0442\u043e\u0447\u043a\u0430"
# DF3 IDs are PREFIX-NN and optional single-letter sub-IDs (MAP-01a, PBR-22b).
IDRE = re.compile(r"(?<![A-Za-z0-9._-])[A-Z][A-Z0-9]*-\d+[a-z]?(?![A-Za-z0-9._-])")
OWNER = re.compile("\u0432\u043b\u0430\u0434\u0435\u043b\u044c\u0446", re.I)
EMPTY = ("", "-", "\u2014", None)


def q(s):
    return json.dumps(s, ensure_ascii=False)


def prefix_tag(task_id):
    return task_id.split("-", 1)[0].lower()


def title_of(text):
    # First sentence, cut at ". ", ": " or " -- " no earlier than 25 characters and outside brackets
    # and quotes, at most 80 on a word boundary (OPS-06, DF2 lesson 2); a bracket left open is dropped.
    t = re.sub(r"\s+", " ", text or "").strip()
    cut = t
    for m in re.finditer(r"\. |: | \u2014 ", t):
        head = t[:m.start()]
        if m.start() >= 25 and head.count("(") == head.count(")") and head.count("\u00ab") == head.count("\u00bb"):
            cut = head
            break
    if len(cut) > 80:
        sp = cut.rfind(" ", 0, 81)
        cut = cut[:sp] if sp >= 25 else cut[:80]
    for a, b in (("(", ")"), ("\u00ab", "\u00bb")):
        if cut.count(a) > cut.count(b) and cut.rfind(a) >= 25:
            cut = cut[:cut.rfind(a)]
    return cut.rstrip(" ,;:.\u2014-\u2192")


def tag_of(area):
    return re.sub(r"\s+", "-", area.strip().lower())


# --- front matter ------------------------------------------------------------

def split(text):
    """(front matter lines, body lines); ValueError if there is no --- block."""
    lines = text.replace("\r\n", "\n").replace("\r", "\n").split("\n")
    if not lines or lines[0].strip() != "---":
        raise ValueError("no front matter")
    for k in range(1, len(lines)):
        if lines[k].strip() == "---":
            return lines[1:k], lines[k + 1:]
    raise ValueError("front matter not closed")


def _scalar(v):
    v = v.strip()
    if v.startswith('"'):
        return json.loads(v)
    if v.startswith("'") and v.endswith("'") and len(v) > 1:
        return v[1:-1].replace("''", "'")
    return v


def _flow(v):
    inner, out, cur, quote = v.strip()[1:-1], [], "", None
    for ch in inner:
        if quote:
            cur += ch
            if ch == quote and not cur.endswith("\\" + quote):
                quote = None
        elif ch in "\"'":
            quote = ch
            cur += ch
        elif ch == ",":
            out.append(cur)
            cur = ""
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [_scalar(x) for x in out if x.strip()]


def fields(fm):
    """Ordered [(key, value, nlines)]; value is a str or a list."""
    out, k = [], 0
    while k < len(fm):
        line = fm[k]
        if not line.strip() or line.lstrip().startswith("#"):
            k += 1
            continue
        m = re.match(r"([A-Za-z_][\w-]*):\s?(.*)$", line)
        if not m:
            raise ValueError("front matter line not understood: " + line)
        key, v = m.group(1), m.group(2).strip()
        n = 1
        if v == "":
            items = []
            while k + n < len(fm) and re.match(r"\s*- ", fm[k + n]):
                items.append(_scalar(fm[k + n].split("- ", 1)[1]))
                n += 1
            val = items if n > 1 else ""
        elif v.startswith("["):
            if not v.endswith("]"):
                raise ValueError("list not closed: " + line)
            val = _flow(v)
        else:
            val = _scalar(v)
        out.append((key, val, n))
        k += n
    return out


def get(fm, key, default=""):
    for k, v, _ in fields(fm):
        if k == key:
            return v
    return default


def render(key, val):
    if isinstance(val, list):
        return "%s: [%s]" % (key, ", ".join(q(x) for x in val))
    if key in ("status", "effort") or re.match(r"\d{4}-\d\d-\d\d$", str(val)):
        return "%s: %s" % (key, val)
    return "%s: %s" % (key, q(val))


def put(fm, key, val):
    """Front matter with key set to val (None removes it); other lines untouched."""
    new = [] if val is None else [render(key, val)]
    for key_, start, n in fields_with_pos(fm):
        if key_ == key:
            return fm[:start] + new + fm[start + n:]
    return fm + new


def fields_with_pos(fm):
    pos, out = 0, []
    for key, _, n in fields(fm):
        while not re.match(re.escape(key) + r":", fm[pos]):
            pos += 1
        out.append((key, pos, n))
        pos += n
    return out


# --- body ----------------------------------------------------------------------

def card_at(body):
    for k, line in enumerate(body):
        if line.startswith(H_CARD):
            return k
    return len(body)


def label_at(body, label):
    end = card_at(body)
    for k in range(end):
        if body[k].startswith("- **%s:** " % label) or body[k] == "- **%s:**" % label:
            return k
    return -1


def label_value(body, label):
    k = label_at(body, label)
    return body[k].split(":** ", 1)[1].strip() if k >= 0 and ":** " in body[k] else ""


def set_label(body, label, value):
    k = label_at(body, label)
    if value in EMPTY:
        return body[:k] + body[k + 1:] if k >= 0 else body
    line = "- **%s:** %s" % (label, value)
    if k >= 0:
        return body[:k] + [line] + body[k + 1:]
    # After the last label line, else after the task text, before the notes and the card.
    last = max([label_at(body, x) for x in LABELS] + [-1])
    if last < 0:
        stop = next((j for j in range(card_at(body)) if body[j].startswith(H_NOTES)), card_at(body))
        while stop > 0 and not body[stop - 1].strip():
            stop -= 1
        last = stop - 1
    return body[:last + 1] + [line] + body[last + 1:]


def set_task_text(body, text):
    k = body.index(H_TASK) if H_TASK in body else -1
    if k < 0:
        return ["", H_TASK, text] + body
    j = k + 1
    while j < len(body) and not body[j].startswith("## ") and not any(
            body[j].startswith("- **%s:**" % x) for x in LABELS):
        j += 1
    tail = body[j:]
    return body[:k + 1] + [text] + ([""] if tail and tail[0].startswith("## ") else []) + tail


def add_note(body, text):
    end = card_at(body)
    k = next((j for j in range(end) if body[j].startswith(H_NOTES)), -1)
    item = "- " + text
    if k < 0:
        stop = end
        while stop > 0 and not body[stop - 1].strip():
            stop -= 1
        return body[:stop] + ["", H_NOTES, item] + ([""] + body[end:] if end < len(body) else body[stop:])
    j = k + 1
    while j < end and not body[j].startswith("## "):
        j += 1
    while j > k + 1 and not body[j - 1].strip():
        j -= 1
    return body[:j] + [item] + body[j:]


def join(fm, body):
    return "\n".join(["---"] + fm + ["---"] + body).rstrip("\n") + "\n"
