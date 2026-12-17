"""Every walk of the image pool expects a hole - LOAD-07."""

import re
import sys
from pathlib import Path

ROOT_DIRS = ("src/render/vulkan",)

# How far after the assignment the guard may be. Four lines covers a blank line,
# a comment and the check; more than that and a reader cannot see them together
# either.
WINDOW = 8

# Either "image_t *img = tr.images.items[i]" or a bare "image = tr.images.items[i]",
# and nothing in between. Written as one optional type rather than as "a word or
# two words", because that form backtracks: `image =` matched it with "imag" as
# the type and "e" as the variable, and then looked for a null test on e.
TAKE = re.compile(r"^\s*(?:(?:const\s+)?image_t\s*\*\s*)?(\w+)\s*=\s*tr\.images\.items\[")


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def takes(text):
    """Every line that takes a slot out of the pool, as (line number, variable)."""
    out = []
    for i, line in enumerate(text.split("\n")):
        m = TAKE.match(line)
        if m:
            out.append((i + 1, m.group(1)))
    return out


def unguarded(text):
    """(line number, variable) for every take of a pool slot with no null test."""
    lines = text.split("\n")
    out = []

    for i, line in enumerate(lines):
        m = TAKE.match(line)
        if not m:
            continue

        name = m.group(1)
        guard = re.compile(r"\b" + re.escape(name) + r"\s*(?:==|!=)\s*(?:NULL|nullptr)\b"
                           r"|\!\s*" + re.escape(name) + r"\b"
                           r"|\bif\s*\(\s*" + re.escape(name) + r"\s*\)")
        window = "\n".join(lines[i + 1:i + 1 + WINDOW])

        if not guard.search(window):
            out.append((i + 1, name))

    return out


def _selftest():
    good = ("\tfor (i = 0; i < n; i++) {\n"
            "\t\timage_t *img = tr.images.items[i];\n"
            "\t\tif ( img == NULL ) {\n\t\t\tcontinue;\n\t\t}\n"
            "\t\tuse( img );\n\t}\n")
    assert unguarded(good) == []

    bad = ("\tfor (i = 0; i < n; i++) {\n"
           "\t\timage_t *img = tr.images.items[i];\n"
           "\t\tuse( img->handle );\n\t}\n")
    assert unguarded(bad) == [(2, "img")], unguarded(bad)

    # The other two spellings a check takes in this tree.
    assert unguarded(bad.replace("use( img->handle );", "if ( !img ) continue;")) == []
    assert unguarded(bad.replace("use( img->handle );",
                                 "if ( img == NULL || img->x ) continue;")) == []
    # An assignment without the declaration, which is how tr_image.cpp writes it.
    plain = "\t\timage = tr.images.items[i];\n\t\tif ( image == NULL ) continue;\n"
    assert unguarded(plain) == []
    assert unguarded("\t\timage = tr.images.items[i];\n\t\tuse(image);\n") == [(1, "image")]
    # A guard further away than the window does not count as one.
    far = ("\t\timage_t *img = tr.images.items[i];\n" + "\t\tx();\n" * 12 +
           "\t\tif ( img == NULL ) continue;\n")
    assert unguarded(far) == [(1, "img")]
    assert takes(good) == [(2, "img")], takes(good)
    assert takes(plain) == [(1, "image")]
    # Comments are not code.
    assert "tr.images.items" not in strip_comments("// tr.images.items[i]\nint x;\n")


_selftest()


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    problems = []
    walks = 0

    for d in ROOT_DIRS:
        for path in sorted((root / d).rglob("*.cpp")):
            text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            if "tr.images.items[" not in text:
                continue
            walks += len(takes(text))
            for line, name in unguarded(text):
                problems.append(
                    f"{path.relative_to(root)}:{line}: {name} is taken from the image "
                    f"pool and used without a null test. A map change that keeps its "
                    f"pictures leaves holes in that list - see R_DropGeneratedImages.")

    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1

    if walks < 3:
        print(f"check_image_pool: only {walks} walk(s) scanned (expected >= 3)", file=sys.stderr)
        return 1

    print(f"checked {walks} walk(s) of the image pool")
    print("OK: every one of them expects a hole")
    return 0


if __name__ == "__main__":
    sys.exit(main())
