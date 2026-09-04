#!/usr/bin/env python3
"""The powers are named in the same order in all three places.

WHY THIS FILE EXISTS.

Academy's classification of the Force powers lived in one array,
games/ja/game/wp_saber.cpp:173, whose entries were labelled by comment:

    0,//FP_SABERATTACK
    0,//FP_SABERDEFEND
    0,//FP_SABERTHROW

while the enum runs FP_SABERTHROW, FP_SABER_DEFENSE, FP_SABER_OFFENSE. Three
labels, one order apart from the thing they labelled, for twenty-three years -
and it cost nothing only because all three values were nought. The first entry
to get a side would have got somebody else's.

The array is gone. What replaced it names each power, so being off by one is no
longer possible IN the list. What is still possible is the three copies of the
NAMES drifting apart:

    code/qcommon/q_shared.h          forcePowers_t, the enum itself
    code/qcommon/df3_force_side.h    DF3_FORCE_SIDE_LIST, the classification
    tests/force_side_test.cpp        the stand-in enum the test compiles against

The middle one is guarded by the compiler in a real build - the switch has no
default, so -Wswitch refuses an unclassified power - but the test's stand-in is
compiled on its own, and a rename in q_shared.h would leave it passing while
meaning something else. So all three are read here and required to agree.

Markers are not powers: FP_FIRST is an alias for FP_HEAL and NUM_FORCE_POWERS is
the count. Both are skipped, by name, and the list of what counts as a marker is
right here rather than inferred - a heuristic that decided what is a marker
would be a fourth thing to keep in step.
"""

import re
import sys
from pathlib import Path

MARKERS = ("FP_FIRST", "NUM_FORCE_POWERS")


def enum_body(text, name):
    """The body of `typedef enum { ... } <name>;`, or None."""
    # [^{}] and not .*? : the lazy form starts at the FIRST `enum` in the file
    # and happily runs through every one in between, so `forcePowers_t` came
    # back with a body beginning EXEC_NOW - an enumerator from a different enum
    # two hundred lines earlier. A body with no braces in it cannot do that.
    m = re.search(r"enum\s*(?:\w+\s*)?\{([^{}]*)\}\s*" + re.escape(name) + r"\s*;",
                  text, re.S)
    return m.group(1) if m else None


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", " ", text)
    return text


def enum_names(body):
    """Enumerators in order, markers dropped, an alias kept only once."""
    out = []
    for part in strip_comments(body).split(","):
        part = part.split("=")[0].strip()
        if not part or not re.fullmatch(r"[A-Za-z_]\w*", part):
            continue
        if part in MARKERS:
            continue
        if part in out:
            continue
        out.append(part)
    return out


def list_names(text):
    """The names in DF3_FORCE_SIDE_LIST, in order."""
    m = re.search(r"#define\s+DF3_FORCE_SIDE_LIST\(X\)(.*?)(?:\n\s*\n|\n[^\s\\])",
                  text, re.S)
    if not m:
        return None
    return re.findall(r"X\(\s*([A-Za-z_]\w*)\s*,", m.group(1))


def first_difference(a, b, name_a, name_b):
    for i in range(max(len(a), len(b))):
        x = a[i] if i < len(a) else "<nothing>"
        y = b[i] if i < len(b) else "<nothing>"
        if x != y:
            return f"{name_a} and {name_b} part at position {i}: {x} against {y}"
    return None


def _selftest():
    body = "\n\tFP_FIRST = 0,//marker\n\tFP_HEAL = 0,//instant\n\tFP_PUSH,\n\tNUM_FORCE_POWERS\n"
    assert enum_names(body) == ["FP_HEAL", "FP_PUSH"], enum_names(body)
    src = "typedef enum {\n\tFP_HEAL,\n\tFP_PUSH,\n\tNUM_FORCE_POWERS\n} forcePowers_t;\n"
    assert enum_names(enum_body(src, "forcePowers_t")) == ["FP_HEAL", "FP_PUSH"]
    assert enum_body(src, "nope_t") is None
    # A different enum earlier in the file must not be swallowed.
    two = "typedef enum {\n\tEXEC_NOW,\n\tEXEC_LATER\n} exec_t;\n\n" + src
    assert enum_names(enum_body(two, "forcePowers_t")) == ["FP_HEAL", "FP_PUSH"], \
        enum_body(two, "forcePowers_t")
    lst = ("#define DF3_FORCE_SIDE_LIST(X) \\\n"
           "\tX( FP_HEAL,   DF3_FORCE_LIGHT   ) \\\n"
           "\tX( FP_PUSH,   DF3_FORCE_NEUTRAL )\n\nint after;\n")
    assert list_names(lst) == ["FP_HEAL", "FP_PUSH"], list_names(lst)
    assert list_names("nothing here") is None
    # A swap is a difference, and it is reported at the first position.
    d = first_difference(["a", "b"], ["b", "a"], "one", "two")
    assert d and "position 0" in d, d
    # A dropped name is a difference even when everything before it matches.
    d = first_difference(["a", "b"], ["a"], "one", "two")
    assert d and "position 1" in d and "<nothing>" in d, d
    assert first_difference(["a"], ["a"], "one", "two") is None


_selftest()


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    shared = root / "code" / "qcommon" / "q_shared.h"
    header = root / "code" / "qcommon" / "df3_force_side.h"
    test = root / "tests" / "force_side_test.cpp"

    for path in (shared, header, test):
        if not path.exists():
            print(f"missing {path}", file=sys.stderr)
            return 2

    body = enum_body(shared.read_text(encoding="utf-8", errors="replace"),
                     "forcePowers_t")
    if body is None:
        print(f"{shared}: no forcePowers_t enum found", file=sys.stderr)
        return 1
    real = enum_names(body)

    classified = list_names(header.read_text(encoding="utf-8", errors="replace"))
    if classified is None:
        print(f"{header}: no DF3_FORCE_SIDE_LIST found", file=sys.stderr)
        return 1

    stand_in_body = enum_body(test.read_text(encoding="utf-8", errors="replace"),
                              "forcePowers_t")
    if stand_in_body is None:
        print(f"{test}: no stand-in forcePowers_t found", file=sys.stderr)
        return 1
    stand_in = enum_names(stand_in_body)

    problems = []
    for other, label in ((classified, str(header)), (stand_in, str(test))):
        d = first_difference(real, other, str(shared), label)
        if d:
            problems.append(d)

    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1

    print(f"checked {len(real)} force power name(s) in 3 place(s)")
    print("OK: the enum, the classification and the test name the same powers "
          "in the same order")
    return 0


if __name__ == "__main__":
    sys.exit(main())
