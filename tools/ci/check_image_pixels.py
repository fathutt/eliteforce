#!/usr/bin/env python3
"""Decoded pictures never touch the zone - LOAD-01.

WHY THIS FILE EXISTS.

A retail load spends 3578 ms of its 9753 decoding 708 pictures on one thread.
Moving that onto workers needs the decoders to touch nothing global, and the
thing they touched was the allocator: every one of them took its output from
R_Malloc, which is CL_Malloc, which is the zone - a single global free list with
no lock. Two decodes on two threads is a corrupted heap, and it does not show up
in the decoder; it shows up in whatever allocates next.

So the pixels come from R_ImageAllocPixels now. That leaves TWO ways to put the
old bug back, and both are silent:

  A DECODER GOES BACK TO THE ZONE. One R_Malloc added to a decode path, in a
  merge or in a hurry, and the thread-safety is gone with nothing to say so.

  A CALLER FREES WITH THE WRONG FUNCTION. The buffer R_LoadImage and
  R_LoadHDRImage hand back is malloc'd, and Z_Free on it walks a zone header
  that is not there. This one is worse than the first: it is a corrupted heap on
  a path that runs on EVERY picture, and it happens the moment someone copies a
  nearby free that is still correct for a zone buffer.

There are twelve call sites of the two loaders and three decoders, and none of
them looks wrong on its own. That is what this checks.

WHAT IT DOES NOT CHECK. Only the file that calls the loader is read, so a buffer
handed off to another translation unit and freed there is invisible. Nothing
does that today; if something starts to, this check will pass and be wrong, and
that is written down here rather than discovered.
"""

import re
import sys
from pathlib import Path

# The functions whose result is a decoded picture from the pixel allocator, and
# WHICH ARGUMENT it comes back in - counting from nought. Written out rather than
# assumed to be the second, because it is not: the savegame's thumbnail decoder
# takes a buffer and a length first, and that call site is the one that was
# wrong. Every loader that hands a caller pixels belongs in this table.
LOADERS = {
    "R_LoadImage": 1,
    "R_LoadHDRImage": 1,
    "LoadJPGFromBuffer": 2,
    "LoadTGAFromBuffer": 3,
    "LoadPNGFromBuffer": 3,
}

# What must never be applied to one of those buffers.
ZONE_FREES = ("R_Z_Free", "Z_Free", "R_Free", "R_Hunk_FreeTempMemory")

# What must never appear inside a decode path.
ZONE_ALLOCS = ("R_Malloc", "R_Z_Malloc", "CL_Malloc", "R_Hunk_AllocateTempMemory",
               "R_Hunk_Alloc")

# And what a picture loader must not call directly. FS_ReadFile is where the
# time of INFLATING a pk3 entry is spent, and a loader that calls it itself puts
# that time inside the decode number where nobody can see it - which is the
# difference between "the decoder is slow" and "the archive is slow", and those
# have completely different answers. R_ImageReadFile is the same call with the
# two halves told apart.
DIRECT_READS = ("FS_ReadFile",)

# The decode paths themselves: the file, and the functions in it that a worker
# thread may end up inside. Named rather than guessed at - tr_image_jpg.cpp also
# holds the JPEG *encoder*, which runs on the main thread for screenshots and is
# entitled to the zone.
DECODERS = {
    "src/render/vulkan/tr_image_tga.cpp": ("LoadTGAFromBuffer", "LoadTGA"),
    "src/render/vulkan/tr_image_png.cpp": ("Read", "ReadBytes", "LoadPNGFromBuffer",
                                        "LoadPNG", "png_print_error",
                                        "png_print_warning"),
    "src/render/vulkan/tr_image_jpg.cpp": ("LoadJPGFromBuffer", "LoadJPG",
                                        "R_JPGOutputMessage"),
}

# Where a caller may live. The whole engine, because the savegame code calls a
# decoder through the renderer interface and it is nowhere near the renderer -
# the first version of this check looked only at src/render/vulkan and passed a
# tree with `Z_Free(image)` on a decoded thumbnail in it.
CALLER_DIRS = ("src",)   # REPO-01: was code, games


def strip_comments(text):
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m.group(0).count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def function_body(text, name):
    """The braces of `... name ( ... ) {` at the top level of a line, or None.

    Brace counting rather than a regex: a decoder is two hundred lines with
    loops in it, and a lazy match to the first `}` would clear a function after
    its third line and call the rest of it somebody else's problem.
    """
    for m in re.finditer(r"\b" + re.escape(name) + r"\s*\(", text):
        # Find the opening brace of the body, if this is a definition at all.
        i = text.find(")", m.end())
        if i < 0:
            continue
        j = i + 1
        while j < len(text) and text[j] in " \t\r\n":
            j += 1
        if j >= len(text) or text[j] != "{":
            continue    # a call or a declaration, not a definition
        depth = 0
        for k in range(j, len(text)):
            if text[k] == "{":
                depth += 1
            elif text[k] == "}":
                depth -= 1
                if depth == 0:
                    return text[j:k + 1]
    return None


def loaded_names(text):
    """Variables that receive a decoded picture, from a call to one of LOADERS."""
    names = set()
    for loader, slot in LOADERS.items():
        for m in re.finditer(r"\b" + re.escape(loader) + r"\s*\(([^;]*?)\)\s*;",
                             text, re.S):
            args = m.group(1).split(",")
            if len(args) <= slot:
                continue
            n = re.fullmatch(r"&\s*([A-Za-z_]\w*)(?:\[\s*\w+\s*\])?",
                             args[slot].strip())
            if n:
                names.add(n.group(1))
    return names


def bad_frees(text, names):
    """Zone frees applied to one of those variables, as (line, text)."""
    out = []
    for i, line in enumerate(text.split("\n"), 1):
        for free in ZONE_FREES:
            for m in re.finditer(r"\b" + re.escape(free) + r"\s*\(\s*([A-Za-z_]\w*)",
                                 line):
                if m.group(1) in names:
                    out.append((i, line.strip(), free, m.group(1)))
    return out


def bad_reads(text, funcs):
    """Direct filesystem reads inside a picture loader, as (function, call)."""
    out = []
    for name in funcs:
        body = function_body(text, name)
        if body is None:
            continue
        for call in DIRECT_READS:
            if re.search(r"\b" + re.escape(call) + r"\s*\(", body):
                out.append((name, call))
    return out


def bad_allocs(text, funcs):
    """Zone allocations inside a decode path, as (function, allocator)."""
    out = []
    for name in funcs:
        body = function_body(text, name)
        if body is None:
            continue
        for alloc in ZONE_ALLOCS:
            if re.search(r"\b" + re.escape(alloc) + r"\s*\(", body):
                out.append((name, alloc))
    return out


def _selftest():
    # A body is found whole, loops and all.
    src = ("void f( int a )\n{\n\tif ( a ) {\n\t\tx();\n\t}\n\ty();\n}\n"
           "void g( void )\n{\n\tz();\n}\n")
    assert "y();" in function_body(src, "f")
    assert "z();" not in function_body(src, "f")
    assert function_body(src, "nope") is None
    # A declaration is not a definition.
    assert function_body("void f( int a );\nint b;\n", "f") is None
    # And a call is not one either - this is the case that made the brace
    # counting necessary, because the first match in a file is often a call.
    two = "void caller(void)\n{\n\tf( 1 );\n}\n" + src
    assert "y();" in function_body(two, "f"), function_body(two, "f")

    # The out parameter is picked up whether or not it is spaced.
    t = "R_LoadImage( name, &pic, &w, &h );\nR_LoadHDRImage(f, & hdr, &w, &h);\n"
    assert loaded_names(t) == {"pic", "hdr"}, loaded_names(t)
    # An array element counts as its array, because that is how tr_sky.cpp
    # loads six faces at once.
    assert loaded_names("R_LoadImage( p, &pics[i], &w, &h );") == {"pics"}
    # The savegame thumbnail: through the interface, over several lines, and the
    # picture is the THIRD argument.
    sv = ("::re.LoadJPGFromBuffer(\n\tjpeg_data,\n\tlen,\n\t&image,\n"
          "\t&width,\n\t&height);\n")
    assert loaded_names(sv) == {"image"}, loaded_names(sv)
    # And the buffer, which is NOT the picture, is not mistaken for it.
    assert "jpeg_data" not in loaded_names(sv)
    # A qualified free counts.
    assert bad_frees("\t\t::Z_Free(image);", {"image"})

    # A zone free of one of them is caught; of anything else is not.
    assert bad_frees("R_Z_Free( pic );", {"pic"})
    assert bad_frees("\tR_Hunk_FreeTempMemory(pic);", {"pic"})
    assert not bad_frees("R_Z_Free( other );", {"pic"})
    assert not bad_frees("R_ImageFreePixels( pic );", {"pic"})

    # A zone allocation inside a named decoder is caught, and one outside it
    # is not - which is the case that keeps the JPEG encoder legal.
    src2 = ("void LoadTGAFromBuffer( int a )\n{\n\tp = R_Malloc( 4, T, 0 );\n}\n"
            "void RE_SaveJPGToBuffer( void )\n{\n\tq = R_Malloc( 4, T, 0 );\n}\n")
    assert bad_allocs(src2, ("LoadTGAFromBuffer",)) == [("LoadTGAFromBuffer", "R_Malloc")]
    assert bad_allocs(src2, ("RE_SaveJPGToBuffer",))    # named, so it would be caught
    assert bad_allocs(src2, ("LoadPNGFromBuffer",)) == []   # absent, not an error

    # A loader that reads the file itself is caught; one that goes through the
    # wrapper is not.
    src3 = ("void LoadTGA( int a )\n{\n\tFS_ReadFile( n, &b );\n}\n"
            "void LoadPNG( int a )\n{\n\tR_ImageReadFile( n, &b );\n}\n")
    assert bad_reads(src3, ("LoadTGA",)) == [("LoadTGA", "FS_ReadFile")]
    assert bad_reads(src3, ("LoadPNG",)) == []

    # Comments do not count as code, either way round.
    c = strip_comments("/* R_Malloc */\nint x;\n// R_Z_Free( pic );\n")
    assert "R_Malloc" not in c and "R_Z_Free" not in c


_selftest()


def main():
    root = Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    problems = []
    checked_files = 0
    checked_names = 0

    for rel, funcs in DECODERS.items():
        path = root / rel
        if not path.exists():
            print(f"missing {path}", file=sys.stderr)
            return 2
        text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
        for name, call in bad_reads(text, funcs):
            problems.append(
                f"{rel}: {name} calls {call} directly. That hides the cost of "
                f"inflating a pk3 entry inside the decode number - use "
                f"R_ImageReadFile. See the note in tr_image_load.cpp.")
        for name, alloc in bad_allocs(text, funcs):
            problems.append(
                f"{rel}: {name} allocates with {alloc}, which is the zone. "
                f"A decode path has to be callable from a worker thread - use "
                f"R_ImageAllocPixels. See tr_image_decode.cpp.")
        checked_files += 1

    for d in CALLER_DIRS:
        for path in sorted((root / d).rglob("*.cpp")):
            text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
            names = loaded_names(text)
            if not names:
                continue
            checked_files += 1
            checked_names += len(names)
            for line, src, free, var in bad_frees(text, names):
                how = ("R_ImageFreePixels" if "/render/vulkan/" in path.as_posix()
                       else "re.FreeImagePixels")
                problems.append(
                    f"{path.relative_to(root)}:{line}: {free}( {var} ) frees a picture "
                    f"handed back by one of {', '.join(sorted(LOADERS))}. Those come "
                    f"from malloc, not from the zone - use {how}.\n    {src}")

    if problems:
        print("\n".join(problems), file=sys.stderr)
        return 1

    if checked_names == 0:
        # The loaders have callers; none found is a search in the wrong place.
        # REPO-01: on the moved tree this found 0 buffers and passed.
        print("check_image_pixels: no decoded-picture buffer found anywhere, so "
              "this check is looking at the wrong tree")
        return 2
    print(f"checked {checked_files} file(s) and {checked_names} decoded-picture "
          f"buffer(s)")
    print("OK: no decode path allocates from the zone or reads a file itself, "
          "and no decoded picture is freed into it")
    return 0


if __name__ == "__main__":
    sys.exit(main())
