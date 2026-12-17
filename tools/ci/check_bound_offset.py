#!/usr/bin/env python3
"""Two bounds that read as right and are not: the offset one and the neighbour one.

Both are the same mistake as the thirty-six literals removed from the .dat
loaders - a size that is not the size of the thing being written - but neither
one looks like a number, so neither one looks wrong.

RULE ONE, THE OFFSET. Writing into the middle of a buffer and bounding the
write by the WHOLE buffer:

    Q_strncpyz(sTemp + strlen(sTemp), src, sizeof(sTemp));

Q_strncpyz is strncpy(dest, src, n-1) then dest[n-1] = 0, so this writes n
bytes starting at an offset, and it does it whatever src is: strncpy pads with
NULs to n-1. Measured under AddressSanitizer against the engine's own
Q_strncpyz, on the one site in the tree that had this shape, with an EMPTY
source string: "WRITE of size 255 ... 0 bytes after global variable 'sTemp' of
size 256". The correct third argument is sizeof(buf) - offset, which is what
Q_strcat four lines below it already does.

RULE TWO, THE NEIGHBOUR. A sizeof of a different member of the same object:

    Q_strncpyz(worldData.baseName, ..., sizeof(worldData.name));

Right today because both are MAX_QPATH, and right for exactly as long as that
stays true - which is the coincidence this project has now removed thirty-six
of. An index is not a difference (arr[i] bounded by sizeof(arr[0]) is the
correct idiom and passes), a member name is.

Run from the repo root, or with the root as the first argument.
"""

import os
import re
import sys

SKIP_DIRS = (".git", "third_party", "build", "node_modules")
SKIP_PARTS = ("third_party/", "/deps/")
FUNCS = ("Q_strncpyz", "Q_strcat")


def split_args(text, start):
    depth = 0
    args = []
    cur = []
    i = start
    while i < len(text):
        c = text[i]
        if c in "([":
            depth += 1
            if depth == 1 and c == "(":
                i += 1
                continue
        elif c in ")]":
            depth -= 1
            if depth == 0:
                args.append("".join(cur))
                return args, i
        if depth == 1 and c == ",":
            args.append("".join(cur))
            cur = []
            i += 1
            continue
        cur.append(c)
        i += 1
    return None, i


def squeeze(s):
    return re.sub(r"\s+", "", s)


def strip_scope(s):
    """A leading :: names the same object."""
    return s[2:] if s.startswith("::") else s


def base_of(dest):
    """The buffer an offset destination writes into, or None if there is no offset."""
    m = re.fullmatch(r"([A-Za-z_][A-Za-z0-9_.\->]*)\+.+", dest)
    if m:
        return m.group(1)
    m = re.fullmatch(r"&([A-Za-z_][A-Za-z0-9_.\->]*)\[.+\]", dest)
    if m:
        return m.group(1)
    return None


def member_of(expr):
    """('object', 'member') for a[i].member or a.member, else None."""
    m = re.fullmatch(r"(.+)\.([A-Za-z_][A-Za-z0-9_]*)", expr)
    if not m:
        return None
    obj = re.sub(r"\[[^\]]*\]", "[]", m.group(1))
    return obj, m.group(2)


def check(root):
    bad = []
    seen = 0
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in SKIP_DIRS]
        for fn in filenames:
            if not fn.endswith((".c", ".cpp", ".h")):
                continue
            path = os.path.join(dirpath, fn)
            rel = os.path.relpath(path, root)
            if any(s in rel.replace(os.sep, "/") for s in SKIP_PARTS):
                continue
            text = open(path, encoding="latin-1").read()
            for func in FUNCS:
                for m in re.finditer(r"\b%s\s*\(" % func, text):
                    args, _ = split_args(text, m.end() - 1)
                    if not args or len(args) != 3:
                        continue
                    # Q_strcat takes the size second, Q_strncpyz third
                    dest = strip_scope(squeeze(args[0]))
                    size = strip_scope(squeeze(args[1] if func == "Q_strcat" else args[2]))
                    seen += 1
                    ln = text.count("\n", 0, m.start()) + 1

                    so = re.fullmatch(r"sizeof\((.+)\)", size)
                    if not so:
                        continue
                    named = strip_scope(so.group(1))

                    base = base_of(dest)
                    if base is not None and named == base:
                        bad.append(
                            "%s:%d: writes at an offset into %s and bounds the "
                            "write by the whole of it. That is %s bytes starting "
                            "part way in, on every call - strncpy pads. Use "
                            "sizeof(%s) minus the offset."
                            % (rel, ln, base, size, base))
                        continue

                    d, n = member_of(dest), member_of(named)
                    if d and n and d[0] == n[0] and d[1] != n[1]:
                        bad.append(
                            "%s:%d: writes %s and takes its size from %s. They "
                            "are the same size today; nothing says they have to "
                            "stay that way."
                            % (rel, ln, dest, size))

    print("checked %d bounded string write(s)" % seen)
    if seen < 50:
        print("FAIL: only %d bounded string write(s) scanned (expected >= 50)" % seen)
        return 1
    if bad:
        for b in bad:
            print("  " + b)
        print("FAIL: %d problem(s)" % len(bad))
        return 1
    print("OK: every bound names the thing being written")
    return 0


if __name__ == "__main__":
    sys.exit(check(sys.argv[1] if len(sys.argv) > 1 else "."))
