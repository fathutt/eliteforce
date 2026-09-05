#!/usr/bin/env python3
"""A .rof for the bench, which is the only way play() can claim anything.

WHY THIS FILE EXISTS AT ALL. play( "PLAY_ROFF", "file.rof" ) is 109 invocations
of retail script and the last of the four commands in this bench whose effect
could not be photographed. sound() cannot be photographed because nothing here
can hear; play() could not be photographed only because nothing here could write
the file it names, and that is a gap in the toolbox rather than a fact about the
bench. Twenty lines of struct.pack close it.

AND THE FAILURE IS SILENT, which is what makes the picture necessary rather than
decorative. CQuake3GameInterface::Play reads

    if ( !Q_stricmp( type, "PLAY_ROFF" ) )
    {
        if ( G_LoadRoff( name ) )
        {
            ...start it...
        }
    }

and there is no else on either if. A wrong type, a missing file, a malformed
one: the command runs, the log line prints in full, and nothing happens. A lane
that read only the log would pass on every one of them.

THE FORMAT, version 1, and it is twelve bytes and then a table:

    "ROFF"                     4 bytes
    version                    int32, 1
    count                      FLOAT - not an int; see below
    count records of           6 floats: origin delta xyz, rotate delta xyz

THE COUNT IS A FLOAT and that is not a transcription error. g_roff.h says so in
its own comment - "There isn't any reason for this to be anything other than an
int, sigh..." - and code/qcommon/df3_roff_check.h exists because the shipped
reader cast it with (int) and nothing else, which is undefined for a NaN. We
write 20.0f where a reader expecting an int would read 0x41A00000. Getting this
wrong produces a file that parses to a nonsense frame count rather than a file
that is rejected, so it is worth stating twice.

WHAT THE DELTAS MEAN. They are PER FRAME, and version 1 has a hard-coded frame
time of 100 ms with a lerp of 10 fps - both set in G_InitRoff, neither in the
file. So twenty frames is two seconds, and a delta of (0,0,4) per frame is
eighty units of travel. For an entity with no client G_Roff scales the delta by
mLerp into s.pos.trDelta and advances pos1, which is to say it moves at a
constant speed rather than snapping.
"""

import argparse
import struct
import sys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out")
    ap.add_argument("--frames", type=int, default=20,
                    help="number of records; at 100 ms each this is the length")
    ap.add_argument("--move", default="0,0,4",
                    help="origin delta PER FRAME, x,y,z")
    ap.add_argument("--rotate", default="0,0,0",
                    help="rotation delta per frame, pitch,yaw,roll")
    # A version-1 file cannot carry a frame rate - the reader hard-codes 100 ms
    # - so there is deliberately no switch for one here. A --version 2 belongs
    # with the fixture that needs note tracks, and that fixture does not exist
    # yet; writing the option now would leave an untested branch in a tool the
    # bench trusts.
    args = ap.parse_args()

    if args.frames < 1:
        sys.exit("a roff with no frames is rejected by the loader, on purpose")

    move = [float(v) for v in args.move.split(",")]
    rot = [float(v) for v in args.rotate.split(",")]
    if len(move) != 3 or len(rot) != 3:
        sys.exit("--move and --rotate each take three numbers")

    blob = b"ROFF" + struct.pack("<i", 1) + struct.pack("<f", float(args.frames))
    for _ in range(args.frames):
        blob += struct.pack("<6f", move[0], move[1], move[2],
                            rot[0], rot[1], rot[2])

    # The size the loader will check against, computed the same way it does, so
    # that a mistake in this tool shows up here and not as a silent no-op three
    # hundred lines into a bench run.
    want = 12 + args.frames * 24
    if len(blob) != want:
        sys.exit("wrote %d bytes, the loader will want %d" % (len(blob), want))

    with open(args.out, "wb") as f:
        f.write(blob)
    print("%s: version 1, %d frames, %d bytes, %s units of travel"
          % (args.out, args.frames, len(blob),
             ",".join("%g" % (v * args.frames) for v in move)))


if __name__ == "__main__":
    main()
