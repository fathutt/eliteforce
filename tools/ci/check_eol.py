#!/usr/bin/env python3
"""The working tree's line endings must be what .gitattributes asks for.

WHY THIS EXISTS. On 19 September everything moved from D: to F:. Somewhere in
that move a Windows git touched the checkout, and Windows git ships
core.autocrlf=true in its system config, so 1303 of 1369 tracked files came
back CRLF while the index stayed LF. Git said nothing - "* text=auto"
normalises on the way in, so `git status` was clean and `git diff` was empty.

WHAT TOLD US, AND WHY THAT WAS THE WRONG MESSENGER. check_retail.py went red
on about thirty data files, each one larger than its recorded size by a small
amount:

    assets/ext_data/df3_tiers.txt: 2830 bytes, and the baseline says 2778

That is one byte per line, which is what a CRLF is, but check_retail cannot say
so: its job is to notice a retail file replacing one of ours, and a tree-wide
EOL conversion looks exactly like thirty files being replaced at once. Worse,
the obvious repair - update the baseline - would have blessed the conversion
and left that gate unable to see a real replacement ever again.

So this check exists to be the one that speaks first, and to break from
something different: check_retail watches CONTENT, this watches ENCODING. Two
gates are worth more than one when they fail for different reasons.

WHAT IT CHECKS. For every tracked file, git reports the index and working-tree
line endings (`git ls-files --eol`) and the eol attribute it resolves for that
path (`git check-attr eol`). A file whose working tree disagrees with its own
attribute is the defect. Files marked eol=crlf are supposed to be CRLF -
tools/verify/verify.bat is the only one today - and binary files have no line
endings to be wrong about.

WHAT IT IS NOT. It does not look at the index, because the index was never
wrong: nothing CRLF has ever been committed here. It does not read file bytes
either; git already knows, and asking git means the answer comes from the same
place the checkout came from.

IF IT CANNOT MEASURE IT FAILS. A check that quietly passes when it could not
run is the bug this repository has now paid for twice - bench_lock.sh returned
0 for a month because its directory had moved, and a lock that was never taken
looked exactly like a lock that was held. So a missing git, or a directory that
is not a checkout, is red here rather than a polite zero.
"""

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
