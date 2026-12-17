#!/usr/bin/env python3
# What q3map2 threw away, counted straight out of the BSP.  (PBR-44/45)
import glob
import os
import struct
import sys

import numpy as np

LM_TILE = 128 * 128 * 3
STYLE_NONE = 255
GRID_ENTRY = 30          # ambient[4][3] directed[4][3] styles[4] latLong[2]
IBSP_GRID_ENTRY = 8      # ambient[3] directed[3] latLong[2]


def scan(path):
    with open(path, "rb") as f:
        head = f.read(8 + 18 * 8)
        ident = head[:4].decode("latin1")
        n = 18 if ident == "RBSP" else 17
        lumps = [struct.unpack("<ii", head[8 + i * 8:16 + i * 8]) for i in range(n)]
        lm_off, lm_len = lumps[14]
        gr_off, gr_len = lumps[15]
        f.seek(lm_off)
        lm = f.read(lm_len)
        f.seek(gr_off)
        gr = f.read(gr_len)

    r = {"ident": ident}

    a = np.frombuffer(lm[:(len(lm) // 3) * 3], dtype=np.uint8).reshape(-1, 3)
    sat = a == 255
    r["lm_texels"] = a.shape[0]
    r["lm_any"] = int(np.count_nonzero(sat.any(axis=1)))
    r["lm_all"] = int(np.count_nonzero(sat.all(axis=1)))
    r["lm_zero"] = int(np.count_nonzero((a == 0).all(axis=1)))
    r["lm_tiles"] = len(lm) / LM_TILE

    styles = 4 if ident == "RBSP" else 1
    entry = GRID_ENTRY if ident == "RBSP" else IBSP_GRID_ENTRY
    cells = len(gr) // entry
    r["cells"] = cells
    g = np.frombuffer(gr[:cells * entry], dtype=np.uint8).reshape(cells, entry) \
        if cells else np.zeros((0, entry), np.uint8)

    if styles == 4:
        amb = g[:, 0:12].reshape(cells, 4, 3)
        dr = g[:, 12:24].reshape(cells, 4, 3)
        st = g[:, 24:28]
    else:
        amb = g[:, 0:3].reshape(cells, 1, 3)
        dr = g[:, 3:6].reshape(cells, 1, 3)
        st = np.zeros((cells, 1), dtype=np.uint8)

    used = st != STYLE_NONE

    def block(mask, ai, di):
        n = int(np.count_nonzero(mask))
        out = {"n": n, "a255": 0, "d255": 0, "dark": 0,
               "d_one": 0, "d_two": 0, "d_three": 0}
        if n == 0:
            return out
        A = ai[mask]
        D = di[mask]
        out["a255"] = int(np.count_nonzero((A == 255).any(axis=1)))
        out["d255"] = int(np.count_nonzero((D == 255).any(axis=1)))
        out["dark"] = int(np.count_nonzero((A.max(axis=1) == 0) & (D.max(axis=1) == 0)))
        hit = (D == 255).sum(axis=1)
        out["d_one"] = int((hit == 1).sum())
        out["d_two"] = int((hit == 2).sum())
        out["d_three"] = int((hit == 3).sum())
        return out

    base = block(used[:, 0], amb[:, 0], dr[:, 0]) if cells else block(
        np.zeros(0, bool), np.zeros((0, 3), np.uint8), np.zeros((0, 3), np.uint8))
    for k, v in base.items():
        r["b_" + k] = v

    if styles == 4 and cells:
        ex = block(used[:, 1:].reshape(-1),
                   amb[:, 1:].reshape(-1, 3), dr[:, 1:].reshape(-1, 3))
    else:
        ex = {"n": 0, "a255": 0, "d255": 0, "dark": 0,
              "d_one": 0, "d_two": 0, "d_three": 0}
    for k, v in ex.items():
        r["x_" + k] = v
    return r


def pct(a, b):
    return 100.0 * a / b if b else 0.0


def main(argv):
    if not argv:
        print("usage: bake_census.py <dir with .bsp> [more dirs...]", file=sys.stderr)
        return 2
    files = []
    for root in argv:
        if os.path.isfile(root):
            files.append(root)
        else:
            files += sorted(glob.glob(os.path.join(root, "**", "*.bsp"), recursive=True))
    if not files:
        print("no .bsp found under: %s" % " ".join(argv), file=sys.stderr)
        return 2

    tot = {}
    print("%-26s %-5s %6s %7s %7s %7s %8s %7s %7s %7s" % (
        "map", "fmt", "lm MB", "any255", "all255", "black",
        "cells", "amb255", "dir255", "styled"))
    for p in files:
        try:
            r = scan(p)
        except Exception as e:                      # noqa: BLE001 - report and go on
            print("%-26s FAILED %s" % (os.path.basename(p)[:26], e))
            continue
        name = os.path.basename(p)[:-4]
        print("%-26s %-5s %6.1f %6.2f%% %6.2f%% %6.2f%% %8d %6.2f%% %6.2f%% %7d" % (
            name[:26], r["ident"], r["lm_texels"] * 3 / 1048576.0,
            pct(r["lm_any"], r["lm_texels"]), pct(r["lm_all"], r["lm_texels"]),
            pct(r["lm_zero"], r["lm_texels"]), r["b_n"],
            pct(r["b_a255"], r["b_n"]), pct(r["b_d255"], r["b_n"]), r["x_n"]))
        for k, v in r.items():
            if isinstance(v, (int, float)):
                tot[k] = tot.get(k, 0) + v

    d_clipped = tot["b_d_one"] + tot["b_d_two"] + tot["b_d_three"]
    print()
    print("TOTAL over %d map(s)" % len(files))
    print("  lightmap texels        %d  (%.0f MB of lump, %.0f tile(s))" % (
        tot["lm_texels"], tot["lm_texels"] * 3 / 1048576.0, tot["lm_tiles"]))
    print("    255 in any channel   %6.2f%%   lower bound on what the bake lost" % pct(
        tot["lm_any"], tot["lm_texels"]))
    print("    255 in all three     %6.2f%%" % pct(tot["lm_all"], tot["lm_texels"]))
    print("    pure black           %6.2f%%   upper bound - includes tile padding" % pct(
        tot["lm_zero"], tot["lm_texels"]))
    print("  light grid, style 0    %d sample(s) in %d cell(s)" % (tot["b_n"], tot["cells"]))
    print("    ambient  on 255      %6.2f%%" % pct(tot["b_a255"], tot["b_n"]))
    print("    directed on 255      %6.2f%%" % pct(tot["b_d255"], tot["b_n"]))
    print("    wholly dark          %6.2f%%" % pct(tot["b_dark"], tot["b_n"]))
    if d_clipped:
        print("    of those clipped directed samples, by channels on the ceiling:")
        print("      one   %8d  %6.2f%%   a hue that was pulled apart" % (
            tot["b_d_one"], pct(tot["b_d_one"], d_clipped)))
        print("      two   %8d  %6.2f%%" % (tot["b_d_two"], pct(tot["b_d_two"], d_clipped)))
        print("      three %8d  %6.2f%%   white, which a bright light may honestly be" % (
            tot["b_d_three"], pct(tot["b_d_three"], d_clipped)))
    print("  light grid, styles 1-3 %d sample(s) in use" % tot["x_n"])
    if tot["x_n"]:
        print("    ambient  on 255      %6.2f%%" % pct(tot["x_a255"], tot["x_n"]))
        print("    directed on 255      %6.2f%%" % pct(tot["x_d255"], tot["x_n"]))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
