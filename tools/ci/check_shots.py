#!/usr/bin/env python3
"""A frame this bench photographs and no check ever opens.

WHAT THIS FOUND, and it was found by counting rather than by reading.

smoke_headless.sh takes just under two hundred screenshots across its lanes.
Twelve of them were named by `screenshot_tga` and by nothing else in the file -
no python3 tga_*.py, no require, no grep. A picture that nothing opens is a
picture that cannot disagree with anything.

Most of the twelve are deliberate and say so in a comment beside them: the
anisotropy rung photographs four frames and compares one pair, because the rest
of its claim is carried by lines in the log and the comment says exactly which
single claim about the picture it can honestly make.

jkx_minlight_lit was not one of those. Its own comment in the config had called
it the control of that lane since the day the lane was written - "if this frame
is the same as the three above then nothing this lane is about is in the
picture" - and no line in the file opened the file. A control that exists as a
picture but not as a claim has never been asked anything, and the three checks
beside it were all DIFFERENCES of two settings, which are blind to everything
the two frames have in common.

SO THIS IS A RATCHET AND NOT A RULE. A frame taken and not read is sometimes
right; a frame taken and not read that NOBODY DECIDED was right is the defect.
The baseline is the list of the ones that were decided, each with the reason,
and it may only shrink. A new unread frame fails the build the day it is added,
which is the only day anybody knows why it is there.

Usage:
    tools/ci/check_shots.py [root]
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

BENCH = "tools/verify/smoke_headless.sh"
BASELINE = "tools/ci/shots-baseline.txt"

# The name has to END at whitespace or the end of the line: `jkx_x_$lit` is not
# a frame called jkx_x_, and reading it as one produces a finding for a name
# nothing takes. That was the first version's only failure and the self-test
# holds it.
TAKEN = re.compile(r'\bscreenshot_tga\s+([A-Za-z0-9_]+)(?![A-Za-z0-9_$])')

# THE NAME IS ONLY HALF OF IT. A frame is read under its own name with a .tga on
# the end, and sometimes assembled from a shell variable - jkx_minlight_$lit,
# jkx_sun_${on}_${yaw}. A literal name that never appears again is the finding;
# an assembled one cannot be traced this way and is counted and printed rather
# than quietly dropped.
ASSEMBLED = re.compile(r'\$')


def read_baseline(path: Path) -> dict:
    """name -> reason. Blank lines and comment lines are ignored."""
    allowed = {}
    if not path.is_file():
        return allowed
    for line in path.read_text(encoding="utf-8").split("\n"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        name, _, reason = line.partition(" ")
        allowed[name] = reason.strip()
    return allowed


def unread(text: str) -> tuple[list[str], int]:
    """Frame names taken and mentioned nowhere else, and the assembled count."""
    taken = []
    assembled = 0

    lines = text.split("\n")
    for line in lines:
        for name in TAKEN.findall(line):
            taken.append(name)
    # An assembled name is one where the token after screenshot_tga carries a
    # dollar. TAKEN cannot match those, so they are counted separately.
    assembled = len(re.findall(r'\bscreenshot_tga\s+[A-Za-z0-9_]*\$', text))

    found = []
    for name in sorted(set(taken)):
        # Every mention of the name in the whole file, minus the ones that ARE
        # the screenshot_tga line. Anything left is somebody reading it.
        mentions = 0
        for line in lines:
            if name not in line:
                continue
            stripped = re.sub(r'\bscreenshot_tga\s+' + re.escape(name) + r'\b',
                              "", line)
            if name in stripped:
                mentions += 1
        if mentions == 0:
            found.append(name)

    return found, assembled


def selftest() -> None:
    """The two answers this has to give, on text small enough to read.

    A RATCHET THAT CANNOT SEE A NEW ENTRY IS A LIST, so the first case is the
    one that matters: a name taken and never mentioned again is found.
    """
    text = (
        'echo "screenshot_tga jkx_read"\n'
        'echo "screenshot_tga jkx_never"\n'
        'python3 "$HERE/tga_mean.py" "$SHOT/jkx_read.tga"\n'
    )
    found, assembled = unread(text)
    assert found == ["jkx_never"], found
    assert assembled == 0, assembled

    # And the assembled shape, which is counted and not reported as a finding.
    text = 'echo "screenshot_tga jkx_x_$lit"\n'
    found, assembled = unread(text)
    assert found == [], found
    assert assembled == 1, assembled


def main() -> int:
    selftest()

    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".").resolve()
    bench = root / BENCH
    if not bench.is_file():
        print(f"no {BENCH} under {root}", file=sys.stderr)
        return 2

    text = bench.read_text(encoding="utf-8")
    found, assembled = unread(text)
    allowed = read_baseline(root / BASELINE)

    new = [name for name in found if name not in allowed]
    gone = [name for name in allowed if name not in found]

    print(f"screenshots: {len(set(TAKEN.findall(text)))} literal name(s) taken, "
          f"{assembled} assembled from the shell")
    print(f"  taken and never read: {len(found)}, of which {len(allowed)} are "
          f"in the baseline with a reason")

    status = 0

    for name in new:
        print(f"{BASELINE}: {name} is photographed and no line in {BENCH} ever "
              f"opens it. Either read it - a frame nobody opens cannot disagree "
              f"with anything - or add it here with the reason it is taken.",
              file=sys.stderr)
        status = 1

    # THE RATCHET'S OTHER DIRECTION, and it is not cosmetic. A name left in the
    # baseline after the frame stopped being taken, or after somebody started
    # reading it, is a licence sitting there for the next frame that happens to
    # take the same name.
    for name in gone:
        print(f"{BASELINE}: {name} is listed as taken-and-not-read, and it is "
              f"now read (or no longer taken). Remove the line: the baseline "
              f"may only shrink.", file=sys.stderr)
        status = 1

    if status == 0:
        print("OK: every frame this bench takes is either read by a check or "
              "written down as deliberately unread")
    return status


if __name__ == "__main__":
    sys.exit(main())
