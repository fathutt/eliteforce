#!/usr/bin/env python3
"""The working tree's line endings must be what .gitattributes asks for."""

import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def git(*args):
    """Run git in the checkout, or die saying so."""
    try:
        out = subprocess.run(
            ("git",) + args, cwd=ROOT, capture_output=True, text=True)
    except OSError as exc:
        print("check_eol: cannot run git (%s)" % exc)
        print("  This check has to ask git, because git is what produced the")
        print("  checkout. Without it there is no measurement, and no")
        print("  measurement is red, not green.")
        sys.exit(1)
    if out.returncode != 0:
        print("check_eol: git %s failed: %s"
              % (" ".join(args), out.stderr.strip()))
        sys.exit(1)
    return out.stdout


def attr_eol(paths):
    """The eol attribute git resolves for each path, in one call.

    One call rather than one per file: check-attr -z reads the list on stdin
    and answers three NUL separated fields per path. A thousand subprocesses
    over 9p is a minute; this is a moment.
    """
    if not paths:
        return {}
    out = subprocess.run(
        ("git", "check-attr", "--stdin", "-z", "eol"),
        cwd=ROOT, input="\0".join(paths) + "\0",
        capture_output=True, text=True)
    if out.returncode != 0:
        print("check_eol: git check-attr failed: %s" % out.stderr.strip())
        sys.exit(1)
    fields = out.stdout.split("\0")
    answer = {}
    for i in range(0, len(fields) - 2, 3):
        answer[fields[i]] = fields[i + 2]
    return answer


def main():
    rows = []
    for line in git("ls-files", "--eol").splitlines():
        # "i/lf    w/crlf  attr/text=auto  \tpath/with spaces.cpp"
        if "\t" not in line:
            continue
        left, path = line.split("\t", 1)
        parts = left.split()
        if len(parts) < 2:
            continue
        rows.append((parts[1], path))

    if not rows:
        print("check_eol: git listed no tracked files, which cannot be right")
        sys.exit(1)

    attrs = attr_eol([p for _, p in rows])

    wrong = []
    for worktree, path in rows:
        if worktree == "w/-text":
            continue                      # binary: no line endings to be wrong
        want = attrs.get(path, "unspecified")
        if want == "crlf":
            expected = "w/crlf"
        else:
            expected = "w/lf"             # lf, or unspecified under eol=lf
        if worktree != expected:
            wrong.append((path, worktree, want, expected))

    if wrong:
        print("check_eol: %d file(s) have line endings their own attribute "
              "does not ask for." % len(wrong))
        print()
        for path, worktree, want, expected in wrong[:40]:
            print("  %-58s is %s, wants %s (eol=%s)"
                  % (path, worktree, expected, want))
        if len(wrong) > 40:
            print("  ... and %d more" % (len(wrong) - 40))
        print()
        print("A whole tree of these means a git with core.autocrlf=true "
              "rewrote the checkout -")
        print("Windows git ships that on by default. The tree is repaired with")
        print()
        print("    git add --renormalize . && git rm --cached -r -q . "
              "&& git reset --hard")
        print()
        print("and NOT by relaxing this check or by moving any baseline: the")
        print("index has never held a CRLF, so nothing committed is at fault.")
        sys.exit(1)

    crlf = sum(1 for w, _ in rows if w == "w/crlf")
    print("check_eol: %d tracked files, %d binary, %d intentionally CRLF - "
          "all as their attributes ask"
          % (len(rows), sum(1 for w, _ in rows if w == "w/-text"), crlf))
    return 0


if __name__ == "__main__":
    sys.exit(main())
