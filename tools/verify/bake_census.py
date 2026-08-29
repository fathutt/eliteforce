#!/usr/bin/env python3
# What q3map2 threw away, counted straight out of the BSP.  (PBR-44/45)
#
# WHY THIS EXISTS. The renderer grew two counters on the same day this was
# written - one in R_LoadLightmaps, one in R_LoadLightGrid - and they count
# exactly these bytes. This counts them without a build, without Vulkan and
# without loading a map, which means it reaches every BSP a retail install has
# instead of the eight the smoke list names. The engine counters stay: they are
# what confirms this on a live load, and they are the ones that will notice if
# the loader ever starts reading something else.
#
#   tools/verify/bake_census.py <dir with .bsp files> [more dirs...]
#
# NOTHING IS COPIED. It reads; it writes numbers to stdout. Point it at a
# retail installation and no retail byte leaves the machine.
#
# WHAT THE NUMBER IS, AND IS NOT.
#
# A texel sitting on 255 is a LOWER bound on clipping, in both directions and
# for different reasons. q3map2 divides the whole bake by its own brightest
# value before writing, so a map can have clipped hard without a single texel
# reaching 255; and a surface under a bright lamp can reach 255 honestly, with
# nothing lost. The count is evidence, not a measurement of the loss - the
# float the compiler had is gone and no arithmetic here brings it back.
#
# WHAT MAKES IT EVIDENCE ANYWAY is the channel split, and it is the reason the
# one/two/three columns are here rather than a single total. A sample on the
# ceiling in ALL THREE channels is white, and white is what a very bright light
# honestly looks like. A sample on the ceiling in ONE channel is a colour that
# was pulled apart: the strongest channel stopped and the other two kept their
# values, so the hue walked away from what the compiler computed. The second
# shape cannot happen honestly at any brightness. On retail it is more than
# nine tenths of every clipped grid sample.
#
# THE DENOMINATOR IS THE OTHER TRAP. RBSP keeps four light styles per grid
# cell and retail fills one on almost every map, marking the rest unused with
# style 255. Counting all four divides every percentage by four and puts a flat
# 75% in a "dark" column, which is not darkness but absence. Only styles in use
# are counted, and the switchable styles are reported apart from style 0,
# because "how much of the always-on bake is clipped" and "how many maps have
# switchable lights at all" are two different questions and the second one is
# the blocker for PBR-46.
#
# A NOTE ON THE BLACK COLUMN. Lightmap tiles are 128x128 and the packer does
# not fill the last one, so a large share of pure black texels is unallocated
# space rather than unlit world. Read that column as an upper bound on darkness
# and nothing more; it is printed because a map with none of it has a packing
# problem worth knowing about.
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
