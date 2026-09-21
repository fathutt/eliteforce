#!/usr/bin/env python3
"""Toolchain complaints that are printed as WARNINGS and therefore survive.

WHY THIS EXISTS. On 07.09 gate c35 failed to link with 45 undefined
references, all of them from one translation unit. The cause was not the
code: the object file tr_shader.cpp.o on the rig was 74% NUL bytes at the
correct length, and the archive step had swallowed it whole.

The toolchain had already said so, four lines into the same log:

    bfd plugin: ...tr_shader.cpp.o: ELF section name out of range
    /usr/bin/ar: warning: ...tr_shader.cpp.o has a corrupt string table index
    /usr/bin/ranlib: warning: ...(tr_shader.cpp.o) has a corrupt string table index

Three tools named the damage, in the log the gate itself wrote, and the gate
walked past all three because none of them is an error. The failure surfaced
120 lines later wearing the costume of a source problem, and cost two gates
before anyone read the top of the log instead of the bottom.

The same shape had already been seen once that day in a SOURCE file:

    blockstream.h:1:1: warning: null character(s) ignored

Both are one thing: a file with the right length and the wrong contents, and
a tool that mentions it in passing. This file turns the mention into a
verdict.

    check_toolchain_noise.py --log FILE     read a build log, fail on any
    check_toolchain_noise.py --objects DIR  walk a build tree, ask every ELF
                                            object whether it still parses
    check_toolchain_noise.py --objects DIR --with-nm
                                            the same walk, using nm as the
                                            judge - forty times slower, and
                                            the thing the fast one is
                                            calibrated against
    check_toolchain_noise.py --check        the self-test, which MUST go red
                                            on the lines the real log carried

Output contract, the same as zone_bounds.py: readable lines to stdout, every
failure one more line beginning "REPORT: ", non-zero exit when there is one.
"""

import os
import re
import shutil
import subprocess
import sys
import tempfile

# EVERY PATTERN HERE WAS SEEN IN A REAL LOG, and the note says where. A
# pattern nobody has watched fire is decoration, not a check.
PATTERNS = [
    (r"has a corrupt string table index",
     "ar/ranlib/nm on the half-NUL tr_shader.cpp.o, gate c35 07.09"),
    (r"ELF section name out of range",
     "the bfd plugin on the same object, gate c35 07.09"),
    (r"null character\(s\) ignored",
     "g++ on blockstream.h after the working tree lost its contents, 07.09"),
    (r"file truncated",
     "binutils, when an archive member stops early"),
    (r"premature end of file",
     "binutils, same family"),
    (r"Input/output error",
     "the kernel, when the read never came back"),
    (r"malformed archive",
     "ar, when the index and the members disagree"),
]

# The self-test feeds these to the log reader. The first block is copied out
# of /root/c35.log; the second is ordinary build noise that MUST stay green,
# because a check that reddens on everything is not a check either.
BAD_LINES = [
    "bfd plugin: src/render/vulkan/CMakeFiles/rdsp-vulkan_x86_64.dir/"
    "tr_shader.cpp.o: ELF section name out of range",
    "/usr/bin/ar: warning: src/render/vulkan/CMakeFiles/rdsp-vulkan_x86_64.dir/"
    "tr_shader.cpp.o has a corrupt string table index",
    "/usr/bin/ranlib: warning: src/render/vulkan/librdsp-vulkan_x86_64.a"
    "(tr_shader.cpp.o) has a corrupt string table index",
    "/root/jkx/src/game/ja/icarus/blockstream.h:1:1: "
    "warning: null character(s) ignored",
]

GOOD_LINES = [
    "[50/139] Building CXX object src/game/jo/game/CMakeFiles/"
    "jogamex86_64.dir/g_mover.cpp.o",
    "/root/jkx/src/game/jo/game/g_combat.cpp:1712:17: warning: this statement "
    "may fall through [-Wimplicit-fallthrough=]",
    "/usr/bin/ld: src/render/vulkan/librdsp-vulkan_x86_64.a(tr_cache.cpp.o): "
    "warning: relocation against `lightmapsNone' in read-only section `.text'",
    "/usr/bin/ld: warning: creating DT_TEXTREL in a PIE",
    "/root/jkx/src/game/jo/game/g_nav.cpp:287:105: warning: the address of "
    "'g_entities' will never be NULL [-Waddress]",
]


def scan_lines(lines):
    """Returns a list of (lineno, pattern note, text) for every hit."""
    hits = []
    compiled = [(re.compile(p), note) for p, note in PATTERNS]
    for n, text in enumerate(lines, 1):
        for rx, note in compiled:
            if rx.search(text):
                hits.append((n, note, text.rstrip()))
                break
    return hits


def report_hits(hits, what):
    for n, note, text in hits:
        print("  line %d: %s" % (n, text))
        print("      (%s)" % note)
    if hits:
        print("REPORT: %s carries %d line(s) in which the toolchain says a "
              "file it was given is damaged. This is not a warning to triage "
              "later - a build made from such a file proves nothing."
              % (what, len(hits)))
    return 1 if hits else 0


# --------------------------------------------------------------------------
# Judging one object file.
#
# nm is the oracle - it is what said "corrupt string table index" on the real
# thing - but it is a process per object, and 1870 of them cost 37 seconds on
# the rig. So the sweep uses a direct read of the ELF header and section
# table, and --check makes the two agree on the same bytes before either is
# believed.
#
# readelf -S is NOT usable as the oracle: on the real corrupt object it exits
# 0 and prints nothing at all. That was tried first, and it reported a clean
# tree while the link was failing on that very file.
# --------------------------------------------------------------------------

ELF_MAGIC = b"\x7fELF"
SHT_NULL = 0


def elf_verdict(path):
    """Returns a reason string when the object is damaged, else None.

    The shape of the real damage, measured: the first quarter of the file
    survived and the rest was NUL at the correct total length. The 64-byte
    header was therefore intact and e_shoff pointed into the NUL region, so
    every section header read as zeroes - which is exactly what "ELF section
    name out of range" means when binutils says it.
    """
    try:
        size = os.path.getsize(path)
        with open(path, "rb") as handle:
            head = handle.read(64)
            if len(head) < 64 or head[:4] != ELF_MAGIC:
                return None          # not an ELF64; not ours to judge
            if head[4] != 2:
                return None          # 32-bit; this tree does not make them
            shoff = int.from_bytes(head[0x28:0x30], "little")
            shentsize = int.from_bytes(head[0x3A:0x3C], "little")
            shnum = int.from_bytes(head[0x3C:0x3E], "little")
            shstrndx = int.from_bytes(head[0x3E:0x40], "little")

            if shnum == 0:
                return "no section headers at all"
            if shentsize < 64:
                return "section header entry size %d is too small" % shentsize
            end = shoff + shnum * shentsize
            if end > size:
                return ("the section table ends at %d, past the end of a "
                        "%d-byte file" % (end, size))
            if shstrndx >= shnum:
                return ("e_shstrndx %d is outside the %d section(s) - this is "
                        "the 'corrupt string table index' binutils reports"
                        % (shstrndx, shnum))

            handle.seek(shoff + shstrndx * shentsize)
            sh = handle.read(64)
            if len(sh) < 64:
                return "the section-name header could not be read"
            sh_type = int.from_bytes(sh[4:8], "little")
            sh_offset = int.from_bytes(sh[0x18:0x20], "little")
            sh_size = int.from_bytes(sh[0x20:0x28], "little")
            if sh_type == SHT_NULL or sh_size == 0:
                return ("the section-name table is empty - the section headers "
                        "read as zeroes, so the file has the right length and "
                        "not the right contents")
            if sh_offset + sh_size > size:
                return ("the section-name table ends at %d, past the end of a "
                        "%d-byte file" % (sh_offset + sh_size, size))
    except OSError as exc:
        return "could not be read: %s" % exc
    return None


def nm_verdict(path):
    """The slow oracle. Returns nm's complaint about DAMAGE, else None.

    Not every word nm says on stderr is damage. "no symbols" is what it says
    about a perfectly good object that defines none, and an early draft of
    this treated that as corruption - which would have painted parts of a
    healthy tree red. Only the sentences in PATTERNS count, and those are the
    ones binutils actually printed over the file that was destroyed.
    """
    try:
        proc = subprocess.run(["nm", "--defined-only", path],
                              stdout=subprocess.DEVNULL,
                              stderr=subprocess.PIPE)
    except OSError as exc:
        return "nm did not run: %s" % exc
    err = proc.stderr.decode("utf-8", "replace").strip()
    if not err:
        return None
    hits = scan_lines(err.splitlines())
    if not hits:
        return None
    return "; ".join(text for _n, _note, text in hits)


def walk_objects(root, oracle=False):
    judge = nm_verdict if oracle else elf_verdict
    bad = []
    total = 0
    for dirpath, _dirnames, filenames in os.walk(root):
        for name in filenames:
            if not name.endswith(".o"):
                continue
            path = os.path.join(dirpath, name)
            total += 1
            why = judge(path)
            if why:
                bad.append((path, why))
    return total, bad


def calibrate_objects():
    """Damage a real object the way the disk damaged one, and watch both
    judges go red on it. Without a real object to copy there is nothing to
    calibrate against, and this says so rather than passing."""
    lines = []
    sample = None
    for root in ("/usr/lib/x86_64-linux-gnu", "/usr/lib/gcc"):
        for dirpath, _d, filenames in os.walk(root):
            for name in filenames:
                if name.endswith(".o"):
                    sample = os.path.join(dirpath, name)
                    break
            if sample:
                break
        if sample:
            break
    if sample is None:
        lines.append("no object file on this machine to damage - the object "
                     "half of this check is NOT calibrated here")
        return lines, 1

    with open(sample, "rb") as handle:
        good = handle.read()
    if len(good) < 256 or good[:4] != ELF_MAGIC:
        lines.append("the sample %s is not an ELF64 object - not calibrated"
                     % sample)
        return lines, 1

    cut = len(good) // 4
    broken = good[:cut] + b"\x00" * (len(good) - cut)

    failed = 0
    tmp = tempfile.mkdtemp(prefix="df3-toolchain-")
    try:
        gpath = os.path.join(tmp, "good.o")
        bpath = os.path.join(tmp, "bad.o")
        with open(gpath, "wb") as handle:
            handle.write(good)
        with open(bpath, "wb") as handle:
            handle.write(broken)

        g_elf, b_elf = elf_verdict(gpath), elf_verdict(bpath)
        g_nm, b_nm = nm_verdict(gpath), nm_verdict(bpath)

        lines.append("sample: %s (%d bytes), damaged from byte %d on"
                     % (sample, len(good), cut))
        lines.append("  intact  - header check: %s   nm: %s"
                     % ("green" if g_elf is None else "RED",
                        "green" if g_nm is None else "RED"))
        lines.append("  damaged - header check: %s   nm: %s"
                     % ("green" if b_elf is None else "RED",
                        "green" if b_nm is None else "RED"))
        if b_elf is not None:
            lines.append("  the header check says: %s" % b_elf)
        if g_elf is not None or g_nm is not None:
            lines.append("  WRONG: an intact object was called damaged")
            failed = 1
        if b_elf is None or b_nm is None:
            lines.append("  WRONG: the damaged object was called intact - "
                         "and this is the exact shape that cost gate c35")
            failed = 1
    finally:
        shutil.rmtree(tmp, ignore_errors=True)
    return lines, failed

def main(argv):
    if len(argv) == 2 and argv[1] == "--check":
        failed = 0

        hits = scan_lines(BAD_LINES)
        print("the four lines the real log carried: %d of %d caught"
              % (len(hits), len(BAD_LINES)))
        if len(hits) != len(BAD_LINES):
            caught = set(n for n, _, _ in hits)
            for i, text in enumerate(BAD_LINES, 1):
                if i not in caught:
                    print("  MISSED: %s" % text)
            failed += 1

        hits = scan_lines(GOOD_LINES)
        print("ordinary build noise that must stay green: %d false alarm(s)"
              % len(hits))
        for _n, _note, text in hits:
            print("  FALSE ALARM: %s" % text)
        if hits:
            failed += 1

        lines, bad = calibrate_objects()
        for line in lines:
            print(line)
        failed += bad

        if failed:
            print("the check is not calibrated, so its number means nothing",
                  file=sys.stderr)
            return 1
        print("OK: %d damaged-file line(s) caught, %d line(s) of ordinary "
              "noise left alone, and a deliberately damaged object went red "
              "under both judges" % (len(BAD_LINES), len(GOOD_LINES)))
        return 0

    if len(argv) == 3 and argv[1] == "--log":
        try:
            with open(argv[2], "r", errors="replace") as handle:
                lines = handle.readlines()
        except IOError as exc:
            print("REPORT: the log could not be read: %s" % exc)
            return 2
        print("read %d line(s) of %s" % (len(lines), argv[2]))
        return report_hits(scan_lines(lines), argv[2])

    if len(argv) in (3, 4) and argv[1] == "--objects":
        oracle = len(argv) == 4 and argv[3] == "--with-nm"
        total, bad = walk_objects(argv[2], oracle)
        print("objects: %d   damaged: %d" % (total, len(bad)))
        for path, why in bad:
            size = os.path.getsize(path)
            with open(path, "rb") as handle:
                nuls = handle.read().count(b"\0")
            print("  %s" % path)
            print("      %d bytes, %d NUL (%d%%)"
                  % (size, nuls, nuls * 100 // max(size, 1)))
            print("      %s" % why)
        if bad:
            print("REPORT: %d object file(s) under %s no longer parse. The "
                  "archive and the link built from them are worthless, and "
                  "the link error will name the SOURCE, not the object."
                  % (len(bad), argv[2]))
            return 1
        return 0

    print(__doc__)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
