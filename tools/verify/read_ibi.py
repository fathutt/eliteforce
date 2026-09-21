#!/usr/bin/env python3
"""A reader for compiled ICARUS scripts, because the bench only had a writer.

make_test_ibi.py writes .ibi; nothing here could read one. That gap mattered
twice over. It means the writer's output has never been checked against
anything except the engine's willingness to run it, and it means no question
about REAL scripts could be answered without the engine either.

The question that made this necessary is the precache pass. Academy's game asks
the interpreter to walk a script at load time and calls back for every ROFF,
sub-script, sound and set target it finds; Outcast has no such pass at all. If
the merged interpreter brings it to Outcast, Outcast starts registering every
sound its scripts name into a table of 380 - and overflowing that table is
G_Error, which in Outcast is a drop. Whether JK2's content fits is a question
about DATA, and answering it means reading JK2's scripts.

    read_ibi.py <file.ibi> [...]              what each script asks for
    read_ibi.py --precache <dir>              the whole precache closure
    read_ibi.py --check                       round-trip against the writer

THIS MIRRORS CIcarus::Precache AND NOTHING ELSE. The four cases it looks for
are the four that call back into the game, taken from
src/game/ja/icarus/IcarusImplementation.cpp:

    ID_CAMERA with TYPE_PATH   -> a ROFF, member 1
    ID_PLAY with "PLAY_ROFF"   -> a ROFF, member 1
    ID_RUN                     -> a sub-script, member 0, AND RECURSES
    ID_SOUND                   -> a sound, member 1 (member 0 is the channel)
    ID_SET with a string first -> a set target, members 0 and 1

The recursion through ID_RUN is the part that makes the count larger than it
looks: what a map registers is the closure over run(), not one file's own
sound() calls.

The format, from make_test_ibi.py, which wrote it:

    header      "IBI\\0"                     4 bytes
                version                     float
    block       id                          int
                member count                int
                flags                       unsigned char
      member    id                          int
                size                        int
                data                        size bytes

THE IDS ARE READ OUT OF THE ENGINE, for the same reason the writer reads them:
they are two unnumbered enums and writing the numbers down here would be right
until somebody adds a token. Retail JK2 files parse with Academy's numbering
because the two games' enums have been compared name by name - 77 of them, all
equal - but the version float found in each file is reported rather than
assumed, so a file from a different compiler says so instead of decoding into
nonsense.
"""

import os
import struct
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from make_test_ibi import read_ids  # noqa: E402


class Truncated(Exception):
    pass


def _int(buf, pos):
    if pos + 4 > len(buf):
        raise Truncated("wanted 4 bytes at %d, file is %d" % (pos, len(buf)))
    return struct.unpack_from("<i", buf, pos)[0], pos + 4


def parse(buf):
    """[(block_id, flags, [(member_id, data), ...]), ...] plus the version."""
    if len(buf) < 8 or buf[:4] != b"IBI\0":
        raise Truncated("not an IBI file: first four bytes are %r" % buf[:4])

    version = struct.unpack_from("<f", buf, 4)[0]
    pos = 8
    blocks = []

    while pos < len(buf):
        block_id, pos = _int(buf, pos)
        count, pos = _int(buf, pos)
        if pos >= len(buf):
            raise Truncated("block header ran off the end at %d" % pos)
        flags = buf[pos]
        pos += 1

        members = []
        for _ in range(count):
            member_id, pos = _int(buf, pos)
            size, pos = _int(buf, pos)
            if size < 0 or pos + size > len(buf):
                raise Truncated("member of %d bytes at %d, file is %d"
                                % (size, pos, len(buf)))
            members.append((member_id, buf[pos:pos + size]))
            pos += size

        blocks.append((block_id, flags, members))

    return version, blocks


def _string(data):
    return data.split(b"\0")[0].decode("latin-1")


def _float(data):
    if len(data) < 4:
        return None
    return struct.unpack_from("<f", data, 0)[0]


def asked_for(buf, ids):
    """What one script asks the game to precache. Mirrors CIcarus::Precache."""
    version, blocks = parse(buf)
    roffs, scripts, sounds, sets = [], [], [], []

    for block_id, _flags, members in blocks:
        if block_id == ids["ID_CAMERA"] and len(members) >= 2:
            if _float(members[0][1]) == float(ids["TYPE_PATH"]):
                roffs.append(_string(members[1][1]))

        elif block_id == ids["ID_PLAY"] and len(members) >= 2:
            if _string(members[0][1]).upper() == "PLAY_ROFF":
                roffs.append(_string(members[1][1]))

        elif block_id == ids["ID_RUN"] and members:
            scripts.append(_string(members[0][1]))

        elif block_id == ids["ID_SOUND"] and len(members) >= 2:
            sounds.append(_string(members[1][1]))

        elif block_id == ids["ID_SET"] and len(members) >= 2:
            if members[0][0] == ids["TK_STRING"]:
                sets.append((_string(members[0][1]), _string(members[1][1])))

    return version, roffs, scripts, sounds, sets


def precache_closure(root, entry_names, ids):
    """What a set of entry scripts registers, following run() the way the game does.

    The game strips the extension and looks the name up under scripts/, so the
    keys here are extensionless paths relative to that directory - the same
    shape ID_RUN carries.
    """
    seen, roffs, sounds, sets = set(), set(), set(), set()
    missing, unreadable = set(), {}
    queue = list(entry_names)

    while queue:
        name = queue.pop().replace("\\", "/").strip().lower()
        if name.endswith(".ibi"):
            name = name[:-4]
        if not name or name in seen:
            continue
        seen.add(name)

        path = os.path.join(root, name + ".ibi")
        if not os.path.isfile(path):
            missing.add(name)
            continue

        try:
            _v, r, s, snd, st = asked_for(open(path, "rb").read(), ids)
        except Truncated as exc:
            unreadable[name] = str(exc)
            continue

        roffs.update(r)
        sounds.update(snd)
        sets.update(st)
        queue.extend(s)

    return {"scripts": seen, "roffs": roffs, "sounds": sounds, "sets": sets,
            "missing": missing, "unreadable": unreadable}


def selftest(ids):
    """Round trip against the writer, which is the only other thing that knows
    this format. Both being wrong the same way is possible; both being wrong
    DIFFERENTLY is what this catches, and that is the failure that would
    otherwise show up as a lane behaving oddly."""
    import subprocess
    import tempfile

    with tempfile.TemporaryDirectory() as tmp:
        out = os.path.join(tmp, "probe.ibi")
        subprocess.check_call(
            [sys.executable, os.path.join(HERE, "make_test_ibi.py"), out,
             "--print", "hello", "--wait", "250", "--run", "common/next",
             "--set", "SET_SPAWNSCRIPT=common/other"],
            stdout=subprocess.DEVNULL)

        version, blocks = parse(open(out, "rb").read())
        _v, roffs, scripts, sounds, sets = asked_for(open(out, "rb").read(), ids)

    problems = []
    if abs(version - 1.57) > 1e-6:
        problems.append("version read back as %r, not 1.57" % version)
    if len(blocks) != 4:
        problems.append("wrote four statements, read %d blocks" % len(blocks))
    if scripts != ["common/next"]:
        problems.append("run() read back as %r" % (scripts,))
    if sets != [("SET_SPAWNSCRIPT", "common/other")]:
        problems.append("set() read back as %r" % (sets,))
    if roffs or sounds:
        problems.append("invented a roff or a sound: %r %r" % (roffs, sounds))

    for p in problems:
        print("read_ibi: %s" % p)
    if problems:
        return 1
    print("read_ibi: round trip against make_test_ibi.py agrees "
          "(4 blocks, version 1.57, run and set read back)")
    return 0


def main(argv):
    ids = read_ids()

    if len(argv) > 1 and argv[1] == "--check":
        return selftest(ids)

    if len(argv) > 2 and argv[1] == "--precache":
        root = argv[2]
        entries = argv[3:]
        if not entries:
            entries = []
            for dirpath, _dirs, files in os.walk(root):
                for f in files:
                    if f.lower().endswith(".ibi"):
                        rel = os.path.relpath(os.path.join(dirpath, f), root)
                        entries.append(rel[:-4].replace(os.sep, "/"))
        got = precache_closure(root, entries, ids)
        # PRINTED BECAUSE AN EMPTY LIST MEANS "EVERYTHING", AND THAT IS A TRAP.
        # Asked for the closure of a directory that holds no scripts, the loop
        # above hands this no names, the walk above that fills them in from the
        # whole tree, and the answer comes back as the corpus total wearing the
        # directory's name. It happened on the first run - a directory called
        # roff, with no .ibi in it, reported 920 sounds. The number was real;
        # the label was not.
        print("entry scripts   : %d" % len(entries))
        print("scripts reached : %d" % len(got["scripts"]))
        print("distinct sounds : %d" % len(got["sounds"]))
        print("distinct roffs  : %d" % len(got["roffs"]))
        print("distinct sets   : %d" % len(got["sets"]))
        print("named but absent: %d" % len(got["missing"]))
        if got["unreadable"]:
            print("unreadable      : %d" % len(got["unreadable"]))
            for name, why in sorted(got["unreadable"].items())[:5]:
                print("    %s: %s" % (name, why))
        return 0

    if len(argv) < 2:
        print(__doc__)
        return 2

    for path in argv[1:]:
        try:
            version, roffs, scripts, sounds, sets = asked_for(
                open(path, "rb").read(), ids)
        except Truncated as exc:
            print("%s: %s" % (path, exc))
            continue
        print("%s: version %.2f, %d roff(s), %d run(s), %d sound(s), %d set(s)"
              % (path, version, len(roffs), len(scripts), len(sounds), len(sets)))
        for s in sounds:
            print("    sound %s" % s)
        for s in scripts:
            print("    run   %s" % s)
        for r in roffs:
            print("    roff  %s" % r)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
