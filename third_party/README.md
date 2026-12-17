# Vendored dependencies

Everything here is someone else's source, kept in the tree at a pinned version.
This file says which version, where it came from, and what was changed - because
a vendored dependency with no provenance is one nobody dares update.

Nothing in this directory is linted, formatted or checked by the gates in
`tools/ci`: `check_ascii.py`, `check_msvc.py`, `check_sources.py` and
`check_strings.py` all skip it. That is deliberate - it is not ours to change,
and a local edit here is a fork we would have to carry forever.

## The licence question

The whole tree is **GPLv2 without the "or later" clause**, inherited from the
Raven/Activision release. That is a narrower constraint than plain GPLv2:
without "or later" we cannot move a file to GPLv3, so anything vendored has to
be compatible with GPLv2 *specifically*.

Public domain, Unlicense, MIT, MIT-0 and BSD all are. **Apache-2.0 is not** -
its patent-termination clause is incompatible with GPLv2, and the usual
resolution ("upgrade to GPLv3") is exactly the one we do not have. Check before
vendoring, not after.

## What is here

| Directory | Version | Licence | Used by |
|---|---|---|---|
| `bc7enc_rdo/` | `b943862` (C++ subset only: `bc7enc.*`, `bc7decomp.*`, `rgbcx.*`; Apache-2.0 `bc7e.ispc` and `lodepng` excluded) | MIT **or** Unlicense (Public Domain), at our choice | offline BC4/BC5/BC7 texture compression in `tools/convert/` (`AST-36`) |
| `dr_libs/` | dr_mp3 0.7.4 | Unlicense **or** MIT-0, at our choice | MP3 decoding, `code/client/snd_codec.cpp` |
| `efsw/` | 1.4.1 | MIT | filesystem watcher for dev hot reload, `src/core/file_watcher.cpp` (`ENG-14`) |
| `jolt/` | v5.7.0 (`Jolt/` CPU library + `LICENSE`; Samples/UnitTests/Shaders/GPU compute excluded) | MIT | rigid-body physics (`jolt`), `src/physics/` (`PHY-11`, `PHY-07`, `PHY-12`, `MIG-11`, `PHY-05`, `PHY-04`) |
| `stb/` | stb_vorbis 1.22 | MIT **or** public domain, at our choice | Ogg Vorbis decoding, same |
| `gsl-lite/` | 0.41.0 | MIT | `shared/qcommon/safe/`, engine and both games |
| `libjpeg-turbo/` | 2.1.5 | IJG + BSD-3 + zlib | texture loading |
| `libpng/` | 1.6.58 | libpng (BSD-like) | texture loading |
| `meshoptimizer/` | v0.25 (`6daea469`) | MIT | offline mesh optimization & LOD generation in `tools/convert/` (`FMT-04`) |
| `minizip/` | from zlib 1.3, 18 Aug 2023 | zlib | `.pk3` reading |
| `recastnavigation/` | v1.6.0 (`6dc1667f`) | zlib | navmesh generation (`recast`) in `tools/convert/` and runtime pathfinding (`detour`) in `src/asset/dfnav.*` and gamecode (`NAV-02`) |
| `vma/` | 3.4.0 | MIT | Vulkan memory allocation |
| `volk/` | header 359 | MIT | Vulkan entry point loading |
| `zlib/` | 1.3, 18 Aug 2023 | zlib | deflate, and under minizip |

## What is fetched instead of vendored

Two dependencies are not here, and both are pulled at configure time with a
pinned tag rather than checked in.

| What | Version | Licence | Why not vendored |
|---|---|---|---|
| Vulkan-Headers | v1.4.359 | **Apache-2.0 OR MIT**, headers only | a directory of headers, and installing an SDK to obtain one is not a trade worth making |
| RmlUi | 6.3 | MIT | twenty-seven megabytes of checkout, against a repository whose whole history is delivered as a git bundle and size-checked on the other side |

**The licence is better than the note used to say.** This was recorded as
Apache-2.0 with the LLVM exception, which is what made it usable at all next to
our GPLv2-without-"or later". As of the version pinned here every header carries
`SPDX-License-Identifier: Apache-2.0 OR MIT`, and MIT is compatible outright - so
the exception is no longer what the argument rests on. Worth re-reading at the
next bump rather than assuming either way.

**The version is volk's, not the newest.** volk is a table of entry points
generated from one `vk.xml` and these are the same registry as declarations, so
the two have a right and a wrong way to disagree - see the `static_assert` over
the volk include in `code/rd-vulkan/vk_local.h`. Equal is the state that needs no
reasoning; before this they were fifty apart.

The rule that everything is vendored is still the rule; these are the exceptions
and they are written down here so the next one has to argue with this table.

RmlUi is built with `RMLUI_FONT_ENGINE none`, which is the line that matters:
FreeType is the library's only mandatory dependency and that setting removes it,
because the font engine behind `Rml::FontEngineInterface` is our own MSDF atlas.

## Updating one

Replace the files, update the version in the table above, and say in the commit
message what changed and why. A dependency that moves without a line in the log
is a dependency nobody can reason about later.

`jpeg-9a`, `libpng`, `zlib` and `minizip` are built from source only when the
matching `UseInternal*` option is on - by default the system or vcpkg copies are
used, and these are the fallback. `gsl-lite`, `vma`, `volk`, `dr_libs` and `stb` are
header-only or single-file and are always compiled in.
