#!/usr/bin/env python3
"""The settings are written beside the old ones and then moved over - CFG-01."""

import re
import sys
from pathlib import Path

TARGET = "src/core/common.cpp"
FUNC = "Com_WriteConfigToFile"

# And the other half of the same guarantee, on the platform where it was broken.
RENAME_TARGET = "src/core/files.cpp"
RENAME_FUNC = "FS_Rename"

# The parameter whose value must NOT be handed straight to the open.
PARAM = "filename"


def strip_comments(text):
    return re.sub(
        r"//[^\n]*|/\*.*?\*/",
        lambda m: "\n" * m.group(0).count("\n") if m.group(0).startswith("/*") else "",
        text,
        flags=re.S,
    )


def function_body(text, name):
    """The braces of a definition of `name`, or None. Brace counting, because
    the function has an if in it and a lazy match to the first close would clear
    it after three lines."""
    for m in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
        i = text.find(")", m.end())
        if i < 0:
            continue
        j = i + 1
        while j < len(text) and text[j] in " \t\r\n":
            j += 1
        if j >= len(text) or text[j] != "{":
            continue        # a call or a declaration
        depth = 0
        for k in range(j, len(text)):
            if text[k] == "{":
                depth += 1
            elif text[k] == "}":
                depth -= 1
                if depth == 0:
                    return text[j:k + 1]
    return None


def opens_the_real_file(body):
    """True if FS_FOpenFileWrite is handed the parameter itself."""
    for m in re.finditer(r"FS_FOpenFileWrite\s*\(\s*([A-Za-z_]\w*)", body):
        if m.group(1) == PARAM:
            return True
    return False


def renames(body):
    return re.search(r"\bFS_Rename\s*\(", body) is not None


def renames_atomically(body):
    """True if the Windows branch replaces with MoveFileEx rather than rename."""
    return re.search(r"\bMoveFileEx[AW]?\s*\(", body) is not None \
        and re.search(r"MOVEFILE_REPLACE_EXISTING", body) is not None


def _selftest():
    ren = ('void FS_Rename( const char *from, const char *to ) {\n'
           '#if defined(_WIN32)\n'
           '\tif ( !MoveFileExA( a, b, MOVEFILE_REPLACE_EXISTING ) ) {\n'
           '\t\tFS_CopyFile( a, b );\n\t}\n'
           '#else\n\tif (rename( a, b )) {}\n#endif\n}\n')
    assert renames_atomically(function_body(ren, RENAME_FUNC))
    assert not renames_atomically(function_body(
        ren.replace("MoveFileExA( a, b, MOVEFILE_REPLACE_EXISTING )", "rename( a, b )"),
        RENAME_FUNC))
    # The flag alone is not enough, and neither is the call alone.
    assert not renames_atomically("MoveFileExA( a, b, 0 );")
    assert not renames_atomically("x = MOVEFILE_REPLACE_EXISTING;")

    good = ('void Com_WriteConfigToFile( const char *filename ) {\n'
            '\tchar temp[64];\n'
            '\tCom_sprintf( temp, sizeof(temp), "%s.new", filename );\n'
            '\tf = FS_FOpenFileWrite( temp );\n'
            '\tif ( !f ) { return; }\n'
            '\tFS_FCloseFile( f );\n'
            '\tFS_Rename( temp, filename );\n'
            '}\n')
    body = function_body(good, FUNC)
    assert body is not None
    assert not opens_the_real_file(body)
    assert renames(body)

    # The bug this exists to refuse.
    bad = good.replace("FS_FOpenFileWrite( temp )", "FS_FOpenFileWrite( filename )")
    assert opens_the_real_file(function_body(bad, FUNC))

    # And the half-done version: a temporary file nothing moves over.
    half = good.replace("\tFS_Rename( temp, filename );\n", "")
    assert not renames(function_body(half, FUNC))

    # A declaration is not a definition, and a call is not one either.
    assert function_body("void Com_WriteConfigToFile( const char *f );\n", FUNC) is None
    two = "void other(void)\n{\n\tCom_WriteConfigToFile( x );\n}\n" + good
    assert renames(function_body(two, FUNC)), function_body(two, FUNC)

    # Comments are not code.
    c = strip_comments("// FS_Rename( a, b );\nint x;\n")
    assert "FS_Rename" not in c


_selftest()


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    path = root / TARGET

    if not path.exists():
        print(f"missing {path}", file=sys.stderr)
        return 2

    body = function_body(strip_comments(path.read_text(encoding="utf-8", errors="replace")),
                         FUNC)
    if body is None:
        print(f"{TARGET}: no definition of {FUNC} found", file=sys.stderr)
        return 1

    problems = []

    if opens_the_real_file(body):
        problems.append(
            f"{TARGET}: {FUNC} opens {PARAM} for writing, which truncates the "
            f"player's settings before a byte of the new ones is written. Write "
            f"to a temporary name and rename it over - see the note in that "
            f"function.")

    if not renames(body):
        problems.append(
            f"{TARGET}: {FUNC} never calls FS_Rename. A temporary file nothing "
            f"moves over means the settings on disk are always the previous "
            f"run's, and nothing says so.")

    rpath = root / RENAME_TARGET
    if not rpath.exists():
        print(f"missing {rpath}", file=sys.stderr)
        return 2

    rbody = function_body(strip_comments(rpath.read_text(encoding="utf-8", errors="replace")),
                          RENAME_FUNC)
    if rbody is None:
        print(f"{RENAME_TARGET}: no definition of {RENAME_FUNC} found", file=sys.stderr)
        return 1

    if not renames_atomically(rbody):
        problems.append(
            f"{RENAME_TARGET}: {RENAME_FUNC} has no MoveFileEx with "
            f"MOVEFILE_REPLACE_EXISTING. C's rename() refuses to overwrite on "
            f"Windows and the fallback copies instead, which is not atomic - so "
            f"the settings file is destroyed for the length of the copy on the "
            f"one platform where anybody plays.")

    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1

    print(f"checked {FUNC}: writes to a name it built, renames it over the real one")
    print(f"checked {RENAME_FUNC}: replaces atomically on Windows as well")
    print("OK: the settings file is replaced atomically")
    return 0


if __name__ == "__main__":
    sys.exit(main())
