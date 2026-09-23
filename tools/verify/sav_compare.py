#!/usr/bin/env python3
"""Two saved games, compared chunk by chunk - the world digest of DET-03.

A replay is right when the world it arrives at is the world the recording
arrived at, and the saved game is the one description of a world the engine
already writes and already reads back. So the digest is not a new serialiser:
it is the .sav, walked chunk by chunk, with CMTM left out - CMTM is the wall
clock at the moment of saving, the one chunk whose job is to differ.

Both games write one framing since save format 17: with sv_compress_saved_games
0 a chunk is [id 4][size 4][data][checksum 4] (Outcast used to write
[id][size][checksum][data][0x1234ABCD]). A file that does not walk that way
is an error rather than a pass. Before 7078bbaf two more chunks differed on every
run - COMM carried stack bytes and GCLI the low half of a pointer - and this
is what found them.

    sav_compare.py A.sav B.sav      exit 0 when they match, 1 when not
"""
import struct
import sys

IGNORED = {"CMTM"}


def chunks(path):
    data = open(path, "rb").read()
    out, i = [], 0
    while i < len(data):
        if i + 12 > len(data):
            raise ValueError("%s: %d stray bytes at the end" % (path, len(data) - i))
        # ids are written as little-endian INT_ID, so the bytes read backwards
        cid = data[i:i + 4][::-1].decode("latin-1")
        size = struct.unpack_from("<I", data, i + 4)[0]
        if size & 0x80000000:
            raise ValueError("%s: chunk %s is compressed; save with sv_compress_saved_games 0" % (path, cid))
        if not all(32 <= ord(c) < 127 for c in cid) or i + 12 + size > len(data):
            raise ValueError("%s: no chunk at byte %d" % (path, i))
        out.append((cid, data[i + 8:i + 8 + size]))
        i += 12 + size
    return out


def main(argv):
    if len(argv) != 3:
        print(__doc__.strip().splitlines()[-1].strip())
        return 2
    try:
        a, b = chunks(argv[1]), chunks(argv[2])
    except (OSError, ValueError) as err:
        print("sav_compare: %s" % err)
        return 2
    if [c for c, _ in a] != [c for c, _ in b]:
        print("sav_compare: the files hold different chunks (%d and %d)" % (len(a), len(b)))
        return 1
    bad = 0
    for n, ((cid, x), (_, y)) in enumerate(zip(a, b)):
        if cid in IGNORED or x == y:
            continue
        bad += 1
        first = next((k for k in range(min(len(x), len(y))) if x[k] != y[k]), min(len(x), len(y)))
        if bad <= 20:
            print("  chunk #%d %s: %d and %d bytes, first difference at %d" % (n, cid, len(x), len(y), first))
    print("sav_compare: %d chunk(s), %d differ (%s not compared)" % (len(a), bad, ", ".join(sorted(IGNORED))))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
