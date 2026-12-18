#!/usr/bin/env python3
"""Refuse string functions that cannot be written safely, and ratchet the rest.

Four groups, treated differently because they are different defects.

BANNED OUTRIGHT. strcpy, strcat, vsprintf and sprintf take no destination size
at all, so a correct call is one where the author checked something the compiler
cannot see. There are none left in the code this gate judges outright; every one
that used to be there was either a measured copy - the same length that was
allocated - or a real overflow reachable from game data. Adding one back is a
decision, not an oversight, so this refuses it rather than counting it.

RATCHETED. strncpy and strncat are bounded in principle: they take a size but do
not terminate. Both still appear in quantity and both need a per-site judgement,
so they are counted per file. A count may fall and may not rise, and a file that
reaches zero drops out of its baseline entirely.

THE RENDERER, RATCHETED RATHER THAN SKIPPED. src/render/vulkan/ used to be in SKIP
in its entirety, on the grounds that we want it diffable against EternalJK - and
both of the overflows found on 31 August were inside it. A whole directory in
SKIP is not a decision about diffability, it is a hole: nothing in it is
counted, so nothing in it can grow. It is ratcheted here instead, in its own
baseline, so the existing calls stay a question and a new one is refused.

SUBTRACTION FROM strlen(). `strlen(x) - 4` in an int is the shape behind four
measured overflows in the two games: the value is size_t, the literal is a guess
about the input, and the result is used as an index. It cannot be banned - some
of them are correct - so it is a ratchet like the others.

Not looked at: third_party/ is vendored upstream source and code/mp3code/ is a
decoder we did not write.

COMMENTS AND LITERALS ARE BLANKED BEFORE ANYTHING IS COUNTED. Without that, a
comment quoting the code it replaced counts as the code it replaced - which is
not a hypothetical: four positions in the baseline were a commented-out
DF3_GetEntityByName in the two df3_script_entity.cpp, and writing down the shipped
form of a defect in the header that fixes it was refused by this gate.

Usage:
    tools/ci/check_strings.py [--update] [root]

--update rewrites every baseline from what is on disk. Use it after a sweep, and
read the diff: every line it moves is a call site that stopped being a question.
"""

from __future__ import annotations

import re
import sys
from pathlib import Path

BANNED = ("strcpy", "strcat", "vsprintf", "sprintf", "strncpy", "strncat")

# Not ours to change.
SKIP = ("third_party/", "src/mp3code/", "build")

# Ours, but judged in its own baseline rather than refused outright.
RENDERER = "src/render/vulkan/"

SUFFIXES = {".cpp", ".c", ".h", ".hpp"}

HERE = Path(__file__).parent
RENDERER_BASELINE = HERE / "strings_renderer_baseline.txt"
STRLEN_BASELINE = HERE / "strlen_math_baseline.txt"
SCANF_BASELINE = HERE / "scanf_width_baseline.txt"

# A call, not a mention: the name followed by an open bracket, with nothing in
# front of it that would make it part of a longer identifier or a member access.
# That last part is what keeps Q_strncpyz, Com_sprintf and str.copy out of the
# count while catching a bare ::strcpy.
CALL = re.compile(
    r"(?<![\w.])(?<!->)(?<!Q_)(?<!Com_)(?:std::)?(" +
    "|".join(BANNED) + r")\s*\("
)

# Bare atof() produces Inf/NaN silently on "1e999" and UB on overflow; use Q_atof().
ATOF_CALL = re.compile(r"(?<![\w.])(?<!->)(?<!Q_)(?:std::)?atof\s*\(")

# A scanf-family call, so that its format can be read out of the argument list.
SCANF_CALL = re.compile(r"(?<![\w.])(?:v)?(?:s|f)?scanf\s*\(")



# strlen( anything, one level of brackets deep ) - a number.
STRLEN_MATH = re.compile(
    r"\bstrlen\s*\((?:[^()]|\([^()]*\))*\)\s*-\s*[0-9]"
)


def blank(text: str, keep_literals: bool = False) -> str:
    """Comments - and, unless asked otherwise, the insides of literals -
    replaced by spaces, newlines kept.

    Line numbers have to survive this, because the banned family reports them.

    keep_literals is for the scanf family, which is ABOUT a literal: the format
    is the thing being judged, so it has to still be there to read.
    """
    out = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            j = text.find("\n", i)
            if j < 0:
                j = n
            out.append(" " * (j - i))
            i = j
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append("".join(" " if ch != "\n" else "\n" for ch in text[i:j]))
            i = j
        elif c in "\"'" and not keep_literals:
            quote = c
            out.append(c)
            i += 1
            while i < n and text[i] != quote:
                if text[i] == "\\" and i + 1 < n:
                    out.append("  " if text[i + 1] != "\n" else " \n")
                    i += 2
                    continue
                out.append(" " if text[i] != "\n" else "\n")
                i += 1
            if i < n:
                out.append(quote)
                i += 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def literal_runs(text: str):
    """The contents of adjacent string literals, joined as the compiler joins
    them: "a" "b" is one format, not two."""
    runs = []
    i = 0
    n = len(text)
    while i < n:
        if text[i] != '"':
            i += 1
            continue
        joined = []
        while i < n and text[i] == '"':
            i += 1
            while i < n and text[i] != '"':
                if text[i] == "\\" and i + 1 < n:
                    joined.append(text[i:i + 2])
                    i += 2
                    continue
                joined.append(text[i])
                i += 1
            i += 1
            j = i
            while j < n and text[j] in " \t\r\n":
                j += 1
            if j < n and text[j] == '"':
                i = j
        runs.append("".join(joined))
    return runs


def unwidthed_in_format(fmt: str) -> int:
    """Conversions in one format that write a string and take no width.

    Walked rather than matched, because "%%s" is a per cent sign followed by an
    s and a regular expression reads it as a conversion. %c writes one
    character; %*s writes nothing.

    THERE IS NO SPECIAL CASE FOR "%%" AND THERE MUST NOT BE ONE. Written as a
    branch that skips both characters it was a branch that could not change an
    answer - the walk already only counts the character after a per cent when
    that character is s or [, and after "%%" it is neither - and a branch that
    cannot change an answer is the same thing as a check that cannot fail. The
    self-test case for "%%s" is still here, because the CLAIM is worth holding
    even though this particular line was not what held it.
    """
    total = 0
    i = 0
    n = len(fmt)
    while i < n:
        if fmt[i] != "%":
            i += 1
            continue
        i += 1
        star = i < n and fmt[i] == "*"
        if star:
            i += 1
        width = False
        while i < n and fmt[i].isdigit():
            width = True
            i += 1
        for mod in ("hh", "ll", "h", "l", "j", "z", "t", "L"):
            if fmt.startswith(mod, i):
                i += len(mod)
                break
        if i < n and fmt[i] in "s[" and not star and not width:
            total += 1
        if i < n and fmt[i] == "[":
            i += 1
            if i < n and fmt[i] == "^":
                i += 1
            if i < n and fmt[i] == "]":
                i += 1
            while i < n and fmt[i] != "]":
                i += 1
        i += 1
    return total


def scanf_unwidthed(text: str) -> int:
    """Conversions in scanf formats that write a string and take no width.

    The text has had its comments blanked and its LITERALS KEPT, because the
    format is the thing being judged.
    """
    total = 0
    for call in SCANF_CALL.finditer(text):
        depth = 0
        i = call.end() - 1
        while i < len(text):
            if text[i] == "(":
                depth += 1
            elif text[i] == ")":
                depth -= 1
                if depth == 0:
                    break
            i += 1
        args = text[call.end():i]
        for run in literal_runs(args):
            if "%" in run:
                total += unwidthed_in_format(run)
                break
    return total


def sources(root: Path):
    for path in sorted(root.rglob("*")):
        if path.suffix not in SUFFIXES or not path.is_file():
            continue
        rel = str(path.resolve().relative_to(root.resolve()))
        if rel.startswith(SKIP):
            continue
        yield rel, path


def measure(text: str):
    """-> (banned, bare atof list, strlen-math count, unwidthed scanf count)

    The one place a source becomes numbers. The self-test goes through here as
    well, because a self-test that prepares its text differently from the
    scanner is a test of a composition nobody uses - which is how the previous
    version of this file came to have a green mutation.
    """
    code = blank(text)
    formats = blank(text, keep_literals=True)
    banned = []
    for match in CALL.finditer(code):
        name = match.group(1)
        banned.append((code.count("\n", 0, match.start()) + 1, name))
    atofs = [
        code.count("\n", 0, match.start()) + 1
        for match in ATOF_CALL.finditer(code)
    ]
    return (banned, atofs, len(STRLEN_MATH.findall(code)),
            scanf_unwidthed(formats))


def scan(root: Path):
    """-> (banned outside the renderer, bare atof list, {file: n} for three families, files_checked)"""
    banned: list[tuple[str, int, str]] = []
    atofs: list[tuple[str, int]] = []
    renderer: dict[str, int] = {}
    strlen_math: dict[str, int] = {}
    scanf: dict[str, int] = {}
    files_checked = 0

    for rel, path in sources(root):
        files_checked += 1
        text = path.read_text(errors="replace")
        if (not any(name in text for name in BANNED)
                and "atof" not in text
                and "strlen" not in text and "scanf" not in text):
            continue

        hits, atof_lines, maths, widths = measure(text)

        if rel.startswith(RENDERER):
            if hits:
                renderer[rel] = len(hits)
        else:
            banned += [(rel, line, name) for line, name in hits]

        if atof_lines:
            atofs += [(rel, line) for line in atof_lines]
        if maths:
            strlen_math[rel] = maths
        if widths:
            scanf[rel] = widths

    return banned, atofs, renderer, strlen_math, scanf, files_checked


def read_baseline(path: Path) -> dict[str, int]:
    if not path.is_file():
        return {}
    out: dict[str, int] = {}
    for raw in path.read_text().splitlines():
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        count, rel = line.split(None, 1)
        out[rel.strip()] = int(count)
    return out


def write_baseline(path: Path, counts: dict[str, int], what: str) -> None:
    lines = [
        f"# {what}, from tools/ci/check_strings.py.",
        "# A count may fall and may not rise.",
        "# Regenerate with: tools/ci/check_strings.py --update",
        "",
    ]
    lines += [f"{counts[p]:4d} {p}" for p in sorted(counts)]
    path.write_text("\n".join(lines) + "\n")


def ratchet(name: str, counts: dict[str, int], path: Path, advice: str) -> bool:
    """True when something grew. Prints what and why it matters."""
    baseline = read_baseline(path)
    grew = sorted(p for p, n in counts.items() if n > baseline.get(p, 0))
    if not grew:
        return False
    print(f"error: {name} grew:")
    for rel in grew:
        print(f"  {rel}: {baseline.get(rel, 0)} -> {counts[rel]}")
    print()
    print(advice)
    print()
    return True


def selftest() -> int:
    """Probes that have to be counted and probes that must not be.

    On every run, not behind a flag: a gate whose self-test is optional is a
    gate whose self-test is not run. Everything here goes through measure(),
    which is the same function the scan uses.
    """
    cases = [
        # text, banned, atof, strlen-math, unwidthed-scanf, why
        ('strcpy( a, b );', 1, 0, 0, 0, "a bare banned call"),
        ('Q_strncpyz( a, b, n );', 0, 0, 0, 0, "the bounded form is not a call site"),
        ('Com_sprintf( a, sizeof(a), "%s", b );', 0, 0, 0, 0, "nor is Com_sprintf"),
        ('x->strcpy( a, b );', 0, 0, 0, 0, "nor is a member of that name"),
        ('std::strcpy( a, b );', 1, 0, 0, 0, "but a qualified one is"),
        ('strncpy( a, b, n );', 1, 0, 0, 0, "strncpy is now banned"),
        ('strncat( a, b, n );', 1, 0, 0, 0, "strncat is now banned"),
        ('atof( s );', 0, 1, 0, 0, "a bare atof call"),
        ('std::atof( s );', 0, 1, 0, 0, "a qualified atof call"),
        ('Q_atof( s );', 0, 0, 0, 0, "Q_atof is the bounded form"),
        ('// atof( s );', 0, 0, 0, 0, "atof in a comment is not code"),
        ('const char *s = "atof( x )";', 0, 0, 0, 0, "atof in a literal is not code"),
        ('// strcpy( a, b );', 0, 0, 0, 0, "A COMMENT IS NOT CODE"),
        ('/* strncpy( a, b, n ); */', 0, 0, 0, 0, "nor is a block comment"),
        ('const char *s = "strcpy( a, b );";', 0, 0, 0, 0, "nor is a literal"),
        ('len = strlen( x ) - 4;', 0, 0, 1, 0, "subtraction from strlen"),
        ('len = strlen(ent->model)-4;', 0, 0, 1, 0, "with no spaces in it"),
        ('len = strlen( x ) + 4;', 0, 0, 0, 0, "addition is not the shape"),
        ('// len = strlen( x ) - 4;', 0, 0, 0, 0, "and a comment is still not code"),
        ('strcpy( a,\nb );\nstrcpy( c, d );', 2, 0, 0, 0, "two on two lines"),
        ('sscanf( s, "%s", buf );', 0, 0, 0, 1, "a scanf string with no width"),
        ('sscanf( s, "%63s", buf );', 0, 0, 0, 0, "one with a width is not a question"),
        ('sscanf( s, "%*s", buf );', 0, 0, 0, 0, "nor is a suppressed one"),
        ('sscanf( s, "%c", buf );', 0, 0, 0, 0, "nor is one character"),
        ('sscanf( s, "%%s", buf );', 0, 0, 0, 0, "nor is a literal per cent"),
        ('sscanf( s, "%[^\\n]", buf );', 0, 0, 0, 1, "a set with no width counts"),
        ('sscanf( s, "%i %s %s", a, b, c );', 0, 0, 0, 2, "two in one format"),
        ('sscanf( s, "%i " "%s", a, b );', 0, 0, 0, 1,
         "ADJACENT LITERALS ARE ONE FORMAT, as the compiler joins them"),
        ('// sscanf( s, "%s", buf );', 0, 0, 0, 0, "and a comment is still not code"),
        ('Com_sprintf( a, n, "%s", b );', 0, 0, 0, 0, "printf is not scanf"),
        ('const char *s = "%s";', 0, 0, 0, 0, "a literal on its own is not a format"),
    ]
    bad = 0
    for text, wantBanned, wantAtof, wantMath, wantScanf, why in cases:
        hits, atofs, maths, widths = measure(text)
        if (len(hits) != wantBanned or len(atofs) != wantAtof
                or maths != wantMath or widths != wantScanf):
            bad += 1
            print(f"self-test: {why}: {text!r} -> "
                  f"{len(hits)}/{len(atofs)}/{maths}/{widths}, wanted "
                  f"{wantBanned}/{wantAtof}/{wantMath}/{wantScanf}", file=sys.stderr)

    # And the line numbers survive blanking, which is what the banned family
    # reports and the only thing blanking could silently ruin.
    hits, _, _, _ = measure('/* a\nb\nc */\nstrcpy( a, b );')
    if hits != [(4, "strcpy")]:
        bad += 1
        print(f"self-test: a comment moved a line number: {hits}", file=sys.stderr)

    return bad


def main() -> int:
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    root = Path(args[0] if args else ".")

    bad = selftest()
    if bad:
        print(f"{bad} self-test failure(s): this gate is not judging what it says",
              file=sys.stderr)
        return 2

    if not (root / "src" / "core" / "q_shared.h").is_file():
        print("run this from the top of the repository", file=sys.stderr)
        return 2

    banned, atofs, renderer, strlen_math, scanf_widths, files_checked = scan(root)
    if files_checked < 100:
        print(f"check_strings: scanned only {files_checked} file(s) (expected >= 100)",
              file=sys.stderr)
        return 1

    if "--update" in sys.argv:
        write_baseline(RENDERER_BASELINE, renderer,
                       "banned string calls per file in the renderer")
        write_baseline(STRLEN_BASELINE, strlen_math,
                       "subtractions from strlen() per file")
        write_baseline(SCANF_BASELINE, scanf_widths,
                       "scanf conversions with no width per file")
        print(f"baselines written: {sum(renderer.values())} in the renderer, "
              f"{sum(strlen_math.values())} strlen subtraction(s), "
              f"{sum(scanf_widths.values())} unwidthed scanf conversion(s)")
        return 0

    failed = False

    if banned:
        failed = True
        print("error: banned string functions (no bound or no guaranteed NUL):")
        for rel, line, name in banned:
            print(f"  {rel}:{line}: {name}")
        print()
        print("Use Q_strncpyz, Q_strcat or Com_sprintf - all three take the size and")
        print("always NUL-terminate. Where the length really is known, memcpy says so")
        print("and this gate agrees.")
        print()

    if atofs:
        failed = True
        print("error: bare atof() call sites:")
        for rel, line in atofs:
            print(f"  {rel}:{line}: atof")
        print()
        print("Use Q_atof() from q_string.h (rejects NaN/Inf and avoids overflow UB).")
        print()

    failed |= ratchet(
        "banned string calls in the renderer", renderer, RENDERER_BASELINE,
        "src/render/vulkan/ is ratcheted rather than refused, because it carries\n"
        "calls we inherited. A NEW one is not inherited: use Q_strncpyz,\n"
        "Q_strcat or Com_sprintf.")

    failed |= ratchet(
        "subtractions from strlen()", strlen_math, STRLEN_BASELINE,
        "strlen() is size_t and the literal is a guess about the input. Four\n"
        "measured overflows in the two games had exactly this shape. If the new\n"
        "one is a test reproducing the old form on purpose, say so in the commit\n"
        "and run --update.")

    failed |= ratchet(
        "scanf conversions with no width", scanf_widths, SCANF_BASELINE,
        "%s and %[ in a scanf format write until whitespace, not until the\n"
        "buffer ends. The width cannot be computed from the call, so this is a\n"
        "ratchet rather than a ban: write the literal width and a static_assert\n"
        "beside the buffer that says the literal is its size minus one.")

    if failed:
        return 1

    print(f"no banned string or bare atof calls; {sum(renderer.values())} in the "
          f"renderer, {sum(strlen_math.values())} subtraction(s) from strlen(), "
          f"{sum(scanf_widths.values())} unwidthed scanf conversion(s)")
    print("OK")
    return 0


if __name__ == "__main__":
    sys.exit(main())
