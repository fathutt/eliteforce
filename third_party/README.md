# Vendored dependencies

Everything here is someone else's source, kept in the tree at a pinned version.
This file says which version, where it came from, and what was changed - because
a vendored dependency with no provenance is one nobody dares update.

Nothing in this directory is linted, formatted or checked by the gates in
`tools/ci`: `check_ascii.py`, `check_msvc.py`, `check_sources.py` and
`check_strings.py` all skip it. That is deliberate - it is not ours to change,
and a local edit here is a fork we would have to carry forever.

## The licence question

Hazard Engine (descending from DF3 Engine, OpenJK, and the Raven/Activision
release) is **GPLv2 without the "or later" clause**. That is a narrower
constraint than plain GPLv2: without "or later" we cannot move a file to GPLv3,
so anything vendored has to be compatible with GPLv2 *specifically*.

Note: single-player simulation files in `src/game/sim/` derived from Ritual
Entertainment's Star Trek: Elite Force II 1.10 Mod SDK retain their original
Ritual Entertainment copyright notices (see [CREDITS.md](../CREDITS.md)). The
engine itself and all dependencies listed here remain GPLv2-only compatible.

Public domain, Unlicense, MIT, MIT-0 and BSD all are. **Apache-2.0 is not** -
its patent-termination clause is incompatible with GPLv2, and the usual
resolution ("upgrade to GPLv3") is exactly the one we do not have. Check before
vendoring, not after.

## What is here

| Directory | Version | Licence | Used by |
|---|---|---|---|
| `bc7enc_rdo/` | `b943862` (C++ subset only: `bc7enc.*`, `bc7decomp.*`, `rgbcx.*`; Apache-2.0 `bc7e.ispc` and `lodepng` excluded) | MIT **or** Unlicense (Public Domain), at our choice | offline BC4/BC5/BC7 texture compression in `tools/convert/` (`AST-36`) and BC7 runtime decode |
| `dr_libs/` | dr_mp3 0.7.4 | Unlicense **or** MIT-0, at our choice | MP3 decoding, `src/audio/snd_codec.cpp` |
| `efsw/` | 1.4.1 | MIT | filesystem watcher for dev hot reload, `src/core/file_watcher.cpp` (`ENG-14`) |
| `jolt/` | v5.7.0 (`Jolt/` CPU library + `LICENSE`; Samples/UnitTests/Shaders/GPU compute excluded) | MIT | rigid-body physics (`jolt`), `src/physics/` (`PHY-11`, `PHY-07`, `PHY-12`, `MIG-11`, `PHY-05`, `PHY-04`) |
| `libjpeg-turbo/` | 2.1.5 | IJG + BSD-3 + zlib | texture loading (uses `nasm` for x86_64 SIMD when `UseInternalJPEG=ON`) |
| `libpng/` | 1.6.58 | libpng (BSD-like) | texture loading |
| `meshoptimizer/` | v0.25 (`6daea469`) | MIT | offline mesh optimization & LOD generation in `tools/convert/` (`FMT-04`) |
| `minizip/` | from zlib 1.3, 18 Aug 2023 | zlib | zip/pak container access (`src/core/files.cpp`, e.g. `assets/shaders.pak`) and offline `.pk3` reading (`tools/migrate/`) |
| `recastnavigation/` | v1.6.0 (`6dc1667f`) | zlib | navmesh generation (`recast`) in `tools/convert/` and runtime pathfinding (`detour`) in `src/asset/dfnav.*` and gamecode (`NAV-02`) |
| `stb/` | stb_vorbis 1.22 | MIT **or** public domain, at our choice | Ogg Vorbis audio decoding (`src/audio/snd_codec.cpp`) |
| `vma/` | 3.4.0 | MIT | Vulkan memory allocation |
| `volk/` | header 359 | MIT | Vulkan entry point loading |
| `zlib/` | 1.3, 18 Aug 2023 | zlib | deflate, and under minizip |

## What is fetched instead of vendored

Four dependencies are pulled at configure time via CMake `FetchContent` at pinned tags/commits (cacheable locally via `FETCHCONTENT_BASE_DIR` / `DF3_DEPS_DIR` for offline builds).

| What | Version | Licence | Why not vendored |
|---|---|---|---|
| Vulkan-Headers | `v1.4.359` | **Apache-2.0 OR MIT**, headers only | a directory of headers, and installing an SDK to obtain one is not a trade worth making |
| RmlUi | `6.3` | MIT | twenty-seven megabytes of checkout, against a repository whose whole history is delivered as a git bundle and size-checked on the other side |
| SDL3 | `release-3.4.14` | zlib | windowing, input, Vulkan surface creation (`src/platform/sdl/`); large cross-platform tree |
| OpenAL Soft | `1.24.3` | **LGPL-2.0-or-later** (shared library; Apache-2.0 HRTF disabled & excluded) | audio output backend (`src/platform/openal/al_sound.cpp`); linked dynamically (`OpenAL32.dll` / `libopenal.so.1`) per LGPL |

**The licence is better than the note used to say.** This was recorded as
Apache-2.0 with the LLVM exception, which is what made it usable at all next to
our GPLv2-without-"or later". As of the version pinned here every header carries
`SPDX-License-Identifier: Apache-2.0 OR MIT`, and MIT is compatible outright - so
the exception is no longer what the argument rests on. Worth re-reading at the
next bump rather than assuming either way.

**The version is volk's, not the newest.** volk is a table of entry points
generated from one `vk.xml` and these are the same registry as declarations, so
the two have a right and a wrong way to disagree - see the `static_assert` over
the volk include in `src/render/vulkan/vk_local.h`. Equal is the state that needs no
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

`libjpeg-turbo`, `libpng`, `zlib` and `minizip` are built from source only when the
matching `UseInternal*` option is on - by default the system or vcpkg copies are
used, and these are the fallback. `vma`, `volk`, `dr_libs` and `stb` are
header-only or single-file and are always compiled in.
