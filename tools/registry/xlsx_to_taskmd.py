#!/usr/bin/env python3
# ===========================================================================
# Copyright (C) 2026 DF3 Engine contributors
#
# Written for DF3 Engine; adapted from DF1/DF2 Engine tools/registry/xlsx_to_taskmd.py.
# DF3 Engine is free software; you can redistribute it and/or modify it under
# the terms of the GNU General Public License version 2 as published by the
# Free Software Foundation -- version 2 only, not "or any later version".
# See CREDITS.md for the provenance and the licences it carries.
# ===========================================================================

"""The one-time move of DF3-Backlog.xlsx into tasks/ (OPS-06).

Usage: xlsx_to_taskmd.py <DF3-Backlog.xlsx> <cards dir> <out tasks dir>

Open rows -> <out>/<epic-folder>/<ID>.md (mapped from Epic via taskfmt.GROUP, else no-group).
Closed rows (including rows on the Open sheet whose status is already closed/cancelled) ->
<out>/archive/<ID>.md (taskmd skips archive/).
The card <cards dir>/<ID>.md, if any, goes in whole under the card heading
(taskfmt.H_CARD). Refuses an existing <out>: no overwrite. Needs openpyxl.
"""

from collections import Counter
import os
import re
import sys

import openpyxl

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from taskfmt import (ARCHIVE, CLOSED_STATUS, EFFORT, EMPTY, FOLDERS, GROUP, H_CARD, H_NOTES, H_TASK, IDRE,  # noqa: E402
                     L_XLSX_STATUS, LABELS, OPEN_STATUS, OWNER, prefix_tag, q, tag_of, title_of)

TODAY = (11, 29)  # migration date: a dd.mm note after this is from the previous year
KEEP_RAW_STATUSES = {"\u0440\u0435\u0448\u0435\u043d\u043e", "\u0441\u043f\u0440\u0430\u0432\u043a\u0430"}


def iso(note_parts):
    for p in reversed(note_parts):
        m = re.match(r"(\d{1,2})\.(\d{1,2})\b", p)
        if m:
            d, mo = int(m.group(1)), int(m.group(2))
            if 1 <= d <= 31 and 1 <= mo <= 12:
                return "%d-%02d-%02d" % (2026 if (mo, d) <= TODAY else 2025, mo, d)
    return ""


def map_status(closed, raw):
    key = raw.strip().lower()
    if closed:
        if key in CLOSED_STATUS:
            return CLOSED_STATUS[key], key in KEEP_RAW_STATUSES
        if key.startswith("\u0441\u043d\u044f\u0442"):
            return "cancelled", True
        return "completed", True
    if key in OPEN_STATUS:
        return OPEN_STATUS[key], False
    return "pending", bool(key)


def main():
    xlsx, cards, out = sys.argv[1:4]
    if os.path.exists(out):
        sys.exit("REFUSED: %s exists (no overwrite)" % out)
    wb = openpyxl.load_workbook(xlsx, read_only=True)

    def rows(name):
        it = wb[name].iter_rows(values_only=True)
        hdr = [str(h) for h in next(it)]
        for r in it:
            if r[0]:
                yield {h: ("" if v is None else str(v).strip()) for h, v in zip(hdr, r)}

    raw_op = list(rows("\u041e\u0442\u043a\u0440\u044b\u0442\u044b\u0435"))
    raw_cl = list(rows("\u0417\u0430\u043a\u0440\u044b\u0442\u044b\u0435"))

    # Historical rows on the Open sheet whose status is already closed/cancelled go to archive/.
    op = [r for r in raw_op if r.get("\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435", "").strip().lower() in OPEN_STATUS]
    cl = [r for r in raw_op if r.get("\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435", "").strip().lower() not in OPEN_STATUS] + raw_cl

    open_ids = {r["ID"] for r in op}
    all_ids = open_ids | {r["ID"] for r in cl}

    cnt = Counter()
    status_table = Counter()
    no_group = []
    cards_used = 0
    open_with_deps = 0
    open_text_blocker = 0

    for closed, rs in ((False, op), (True, cl)):
        for r in rs:
            i = r["ID"]
            blk = r.get("\u0411\u043b\u043e\u043a\u0435\u0440", "")
            raw_st = r.get("\u0421\u043e\u0441\u0442\u043e\u044f\u043d\u0438\u0435", "")
            st, keep_raw = map_status(closed, raw_st)
            status_table[(closed, raw_st, st)] += 1

            notes = [p.strip() for p in r.get("\u0417\u0430\u043c\u0435\u0442\u043a\u0430", "").split("||") if p.strip()]
            card = os.path.join(cards, i + ".md")
            card_text = open(card, encoding="utf-8").read() if os.path.exists(card) else None

            deps = [] if closed else sorted({d for d in IDRE.findall(blk) if d in open_ids and d != i})
            if not closed:
                if deps:
                    open_with_deps += 1
                elif blk not in EMPTY:
                    open_text_blocker += 1

            tags = [prefix_tag(i)]
            if r.get("\u041e\u0431\u043b\u0430\u0441\u0442\u044c") not in EMPTY:
                t_area = tag_of(r["\u041e\u0431\u043b\u0430\u0441\u0442\u044c"])
                if t_area not in tags:
                    tags.append(t_area)
            if not closed and raw_st.strip().lower() == "\u0447\u0430\u0441\u0442\u0438\u0447\u043d\u043e":
                tags.append("partial")
            if not closed and OWNER.search(blk):
                tags.append("owner")

            fm = [
                "id: " + q(i),
                "title: " + q(title_of(r.get("\u0417\u0430\u0434\u0430\u0447\u0430", "")) or i),
                "status: " + st,
            ]
            if EFFORT.get(r.get("\u0420\u0430\u0437\u043c.", "")):
                fm.append("effort: " + EFFORT[r["\u0420\u0430\u0437\u043c."]])
            fm.append("tags: [%s]" % ", ".join(q(t) for t in tags))
            if deps:
                fm.append("dependencies: [%s]" % ", ".join(q(x) for x in deps))
            if r.get("\u042d\u043f\u0438\u043a") not in EMPTY:
                fm.append("phase: " + q(r["\u042d\u043f\u0438\u043a"]))
            if closed and iso(notes):
                fm.append("%s: %s" % ("completed_at" if st == "completed" else "cancelled_at", iso(notes)))

            body = ["", H_TASK, r.get("\u0417\u0430\u0434\u0430\u0447\u0430", "")]
            for k in LABELS:
                if k == L_XLSX_STATUS:
                    if keep_raw:
                        body.append("- **%s:** %s" % (k, raw_st))
                elif r.get(k) not in EMPTY:
                    body.append("- **%s:** %s" % (k, r[k]))
            if notes:
                body += ["", H_NOTES] + ["- " + p for p in notes]
            if card_text is not None:
                body += ["", H_CARD, ""] + card_text.replace("\r\n", "\n").rstrip("\n").split("\n")
                cards_used += 1

            if closed:
                sub = ARCHIVE
            else:
                sub = GROUP.get(r.get("\u042d\u043f\u0438\u043a", ""), "no-group")
                if sub not in FOLDERS:
                    sys.exit("REFUSED: %s mapped to unknown folder %r" % (i, sub))
                if sub == "no-group":
                    no_group.append(i)

            d = os.path.join(out, sub)
            os.makedirs(d, exist_ok=True)
            path = os.path.join(d, i + ".md")
            if os.path.exists(path):
                sys.exit("REFUSED: two rows with ID " + i)
            with open(path, "w", encoding="utf-8", newline="\n") as f:
                f.write("\n".join(["---"] + fm + ["---"] + body) + "\n")
            cnt[sub] += 1

    orphan_cards = sorted(
        f[:-3] for f in os.listdir(cards)
        if f.endswith(".md") and f != "_template.md" and f[:-3] not in all_ids
    ) if os.path.isdir(cards) else []

    print("open=%d closed=%d files=%d cards=%d" % (len(op), len(cl), sum(cnt.values()), cards_used))
    print("folders:", dict(sorted(cnt.items())))
    print("no_group:", no_group)
    print("orphan_cards:", orphan_cards)
    print("blockers: with_open_deps=%d text_only=%d" % (open_with_deps, open_text_blocker))
    print("status_map:")
    for (closed, raw_st, st), n in sorted(status_table.items(), key=lambda kv: (kv[0][0], -kv[1], kv[0][1])):
        print("  %-6s %-11s %3d  %s" % ("closed" if closed else "open", st, n, raw_st))


if __name__ == "__main__":
    main()
