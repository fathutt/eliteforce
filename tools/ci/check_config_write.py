#!/usr/bin/env python3
"""The settings are written beside the old ones and then moved over - CFG-01.

WHY THIS FILE EXISTS, AND WHY IT IS NOT THE LANE.

FS_FOpenFileWrite truncates. The moment Com_WriteConfigToFile opens the player's
config, every archived cvar and every key binding they have ever set is gone from
the disk, and it exists again only once the last byte is written. That function
runs on the way OUT of the process - which is exactly when a machine gets shut
down, a driver takes the process with it, or somebody closes the window twice.
So it writes to a temporary name and renames it over the real one, and a rename
over an existing file is atomic on every platform this builds for.

The lane beside this (DF3_SMOKE_CONFIG) proves the settings survive the RENAME of
the file - it plants a config of the old name, runs, and reads the disk. It
cannot prove the write is atomic: a version that writes straight to config.cfg
produces exactly the same disk afterwards. The only difference between the two is
in the source, and the only moment the difference matters is a moment a bench
cannot arrange. So this is a source check, and it says so rather than pretending
the lane covers it.

Two rules, both about the same function:

  IT DOES NOT OPEN THE NAME IT WAS GIVEN. FS_FOpenFileWrite( filename ) is the
  bug: it truncates the real file. The name opened has to be one the function
  built.

  IT RENAMES AFTERWARDS. A temporary file that is never moved over is worse than
  no temporary file at all - the settings on disk are then always the previous
  run's, and nothing says so.

AND A THIRD, ABOUT THE RENAME ITSELF. C's rename() refuses to overwrite an
existing file on Windows, and FS_Rename's fallback under it - copy, then delete -
turned every such rename into a copy. A copy over the real file is exactly the
failure the temporary was introduced to prevent. Seen in a log on the machine it
matters on, twice in one run:

    copy ...\home\jedi academy\config.cfg.new to ...\config.cfg

The Linux bench cannot catch that: rename(2) replaces the destination there and
the fallback is dead code. So the Windows branch has to be checked in the source,
by name.
"""

import re
import sys
from pathlib import Path

TARGET = "code/qcommon/common.cpp"
FUNC = "Com_WriteConfigToFile"

# And the other half of the same guarantee, on the platform where it was broken.
RENAME_TARGET = "code/qcommon/files.cpp"
RENAME_FUNC = "FS_Rename"

# The parameter whose value must NOT be handed straight to the open.
PARAM = "filename"


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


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
