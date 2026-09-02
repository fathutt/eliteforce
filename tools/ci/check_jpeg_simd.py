#!/usr/bin/env python3
"""The bundled jpeg decoder still has its assembly in it.

WHY THIS FILE EXISTS.

DEP-13 vendored libjpeg-turbo's x86_64 SIMD, and the thing it was fixing was
INVISIBLE.  A build with WITH_SIMD off compiles jsimd_none.c, links, runs, draws
every picture correctly and passes every lane in this tree; it is simply two to
three times slower at the one job the library was chosen for.  That is how the
Windows build spent weeks decoding retail textures with no assembly at all while
the Linux bench - which links the SYSTEM libjpeg-turbo, assembly included - said
the decoder was fine.  See the note above WITH_SIMD in
third_party/libjpeg-turbo/CMakeLists.txt.

So the loss has to be made loud, and the only place it is visible is the built
archive: jsimd_none.c defines jsimd_can_* and nothing else, while the assembly
defines a hundred entry points ending in _sse2 and _avx2.  Ask for a handful of
them by name and the difference is a check instead of a mystery.

Read as BYTES rather than through nm, deliberately: this runs over the Windows
cross-build's archive as well, and a symbol table is a symbol table.  The names
are in it either way and there is no toolchain to be missing.

  usage: check_jpeg_simd.py <build-dir>
"""

import sys
from pathlib import Path

# One from each family that carries real work, so that a partial vendoring - a
# directory half copied, a glob that stopped matching - cannot pass by leaving
# the colour converter behind and nothing else.
#
# ARCHIVE MEMBERS ARE NOT ENOUGH ON THEIR OWN. A file's NAME appears in an ar
# header whether or not the assembler produced anything from it, so every name
# here is a SYMBOL that only exists if that file assembled: it is spelled
# differently from the object it lives in.
WANTED = [
	b"jsimd_idct_islow_sse2",           # jidctint-sse2.asm - the inverse DCT
	b"jsimd_idct_islow_avx2",           # and its wider twin
	b"jsimd_ycc_rgb_convert_sse2",      # jdcolor-sse2.asm  - colour conversion
	b"jsimd_ycc_rgb_convert_avx2",
	b"jsimd_h2v2_merged_upsample_sse2", # jdmerge-sse2.asm  - upsampling
	b"jsimd_h2v2_fancy_upsample_avx2",  # jdsample-avx2.asm
	b"jsimd_huff_encode_one_block_sse2",# jchuff-sse2.asm
	b"jsimd_quantize_sse2",             # jquanti-sse2.asm
	b"jsimd_can_ycc_rgb",               # the dispatcher in simd/x86_64/jsimd.c
]

# Written as one path rather than searched for, so that a stale build directory
# from an older tree - jpeg-9a was here until 26 August, and its leftovers are
# still on this bench - cannot answer for the current one.
ARCHIVES = (
	"third_party/libjpeg-turbo/libbundled_libjpeg.a",
	"third_party/libjpeg-turbo/bundled_libjpeg.lib",
	"third_party/libjpeg-turbo/Release/bundled_libjpeg.lib",
)


def main(argv):
	if len(argv) != 2:
		print("usage: check_jpeg_simd.py <build-dir>", file=sys.stderr)
		return 2

	root = Path(argv[1])
	found = [root / name for name in ARCHIVES if (root / name).is_file()]
	if not found:
		print("no bundled libjpeg archive under %s - looked for:" % root,
		      file=sys.stderr)
		for name in ARCHIVES:
			print("  %s" % (root / name), file=sys.stderr)
		print("This build did not build our copy of libjpeg-turbo at all, "
		      "which is what UseInternalLibs=ON is for.", file=sys.stderr)
		return 1

	archive = found[0]
	blob = archive.read_bytes()

	missing = [name for name in WANTED if name not in blob]
	if missing:
		print("the bundled libjpeg in %s has no assembly in it." % archive,
		      file=sys.stderr)
		print("missing %d of %d entry point(s):" % (len(missing), len(WANTED)),
		      file=sys.stderr)
		for name in missing:
			print("  %s" % name.decode(), file=sys.stderr)
		print("", file=sys.stderr)
		print("This is what WITH_SIMD off looks like: it builds, it links, it "
		      "draws every picture correctly, and it decodes them two to three "
		      "times slower with no other sign. See the note above WITH_SIMD in "
		      "third_party/libjpeg-turbo/CMakeLists.txt.", file=sys.stderr)
		return 1

	print("checked %s: %d SIMD entry point(s), all present"
	      % (archive.name, len(WANTED)))
	print("OK: the bundled jpeg decoder was built with its assembly")
	return 0


if __name__ == "__main__":
	sys.exit(main(sys.argv))
