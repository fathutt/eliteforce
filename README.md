# DF3 Engine

A single-player engine for **Jedi Knight II: Jedi Outcast** and **Jedi Knight: Jedi Academy**, built on
Vulkan 1.3.

Forked from [OpenJK](https://github.com/JACoders/OpenJK) with a modernized Vulkan 1.3 PBR renderer derived from
[JKSunny/EternalJK](https://github.com/JKSunny/EternalJK) and [Quake3e](https://github.com/ec-/Quake3e). Multiplayer, OpenGL renderers, legacy Ghoul2/MD3/ICARUS, and `.pk3` runtime dependencies have been replaced by DF3's own retail-free asset formats (`.dfw`, `.dfl`, `.dfnav`, `.dfo 2.0`, `.dfm`, `.dfscript`, `text/<lang>/*.def`).

Migrated game data lives outside git under `data/<id>/` (migrated once from legally owned copies via `df3migrate`). This repository contains the engine, gamecode, offline tools, tests, and task registry.

---

## Status

| | |
|---|---|
| Builds | both engines and both game libraries, on Linux and Windows |
| Renderer | Vulkan only. `rd-vanilla` and the runtime renderer loader are both gone |
| Language | C++20, `-Wall -Wextra` |
| Platforms | Windows x64, Linux x64 |
| Under test | both games reach a loaded map, run `.dfscript`/Recast/OpenAL/RmlUi, draw a frame and quit on every commit (`--null-gpu` + `lavapipe` validation + 84 C++ unit tests under ASan/UBSan). See `tools/verify` |
| Hardware verified | Vulkan PBR lighting, offline HDR lightmaps + `.ktx2` IBL probes, POM, SSS, physical glass refraction, Bloom, Disc Bokeh DoF, and 16:9 cinematics verified on NVIDIA RTX 3070 (Windows MSVC Release) |

One engine binary runs both games. Migrated games live under `data/<id>/` (each with
`game.dfscript`), and the engine discovers and lets you select or switch games in-process
without a separate launcher:

    df3.x86_64                     # auto-enters if 1 game, opens game picker if 2+
    df3.x86_64  +set com_game ja   # Jedi Academy (jagamex86_64)
    df3.x86_64  +set com_game jo   # Jedi Outcast (jogamex86_64)

---

## Building

### Linux

```sh
sudo apt install cmake ninja-build libsdl2-dev libjpeg-dev libpng-dev \
                 zlib1g-dev libopenal-dev libgl1-mesa-dev libvulkan-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
```

Shaders are compiled into `assets/shaders.pak` when `glslc` is on the path - it ships with the Vulkan
SDK. Without it the build still completes and the engine has no shaders to load, which it will say.

`nasm` is needed on top of that for `-DUseInternalLibs=ON`, and for the Windows build in any form:
that configuration builds our own copy of libjpeg-turbo, whose speed is hand-written assembly.
Its absence is an error rather than a silent fallback to the portable C - a decoder that quietly
loses its assembly is two to three times slower and looks exactly like a correct build.

### Windows

Visual Studio 2022, x64. Dependencies via vcpkg:

```
vcpkg install sdl2[core,vulkan]:x64-windows libjpeg-turbo:x64-windows libpng:x64-windows zlib:x64-windows
cmake -B build -DCMAKE_TOOLCHAIN_FILE=<vcpkg>/scripts/buildsystems/vcpkg.cmake
cmake --build build --config Release
```

### Options

Everything is ON by default; these are for building less than all of it.

| Option | Default | What it does |
|---|---|---|
| `BuildEngine` | `ON` | the engine, which is one binary for both games |
| `BuildJAGame` / `BuildJOGame` | `ON` | the gamecode: Jedi Academy, Jedi Outcast |
| `BuildRdVulkan` | `ON` | the renderer, which is linked into the engine rather than loaded |
| `BuildTests` | `OFF` | the unit tests |
| `DF3_BUILD_SHADERS` | auto | on when `glslc` is found |
| `DF3_WARNINGS_AS_ERRORS` | `OFF` | `-Werror` / `/WX` |
| `DF3_ENABLE_ASAN` / `_UBSAN` / `_TSAN` | `OFF` | sanitizers |

---

## The gates

There is no style guide to read. Every rule this project has is a script in `tools/ci/`, and
each script says in its own header what it refuses and which defect it is there to prevent.
That is deliberate: a rule written down in a document and also in a checker is a rule that
will one day disagree with itself, and the checker is the copy that runs.

```sh
tools/ci/local.sh              # everything, fourteen stages, ~35 minutes cold
tools/ci/local.sh policy       # just the gates, ~10 seconds
```

`policy` is the one worth running constantly. It runs 44+ automated checks (`tools/ci/check_*.py`), `shadergen verify --strict`, `taskops.py --check`, and workflow linting (`actionlint`/`shellcheck`), each existing because something got through once:

| Check | Refuses |
|---|---|
| `check_ascii.py` | non-Latin characters in code |
| `check_layering.py` | a new include that points up a layer - engine into game, render into game |
| `check_interface.py` | the engine seeing more of the gamecode than it does today |
| `check_sources.py` | a source on disk that no CMake list builds, and project files for any build system that is not CMake |
| `check_cvars.py` | one setting registered under two names, or two spellings of one name |
| `check_msvc.py` | declaration shapes that only MSVC accepts |
| `check_commits.py` | a commit message that points at a conversation |
| `actionlint` | broken workflows. **Install `shellcheck` too** - without it actionlint reads the YAML and skips every `run:` block, silently |

Two of those are ratchets rather than gates: `check_layering.py` carries 25 inherited violations in
`tools/ci/layering_baseline.txt` and `check_interface.py` carries a line count. Both files may shrink
and never grow.

The rest of `local.sh` is builds - Release, Debug, Windows cross, sanitizers - the unit tests, and six
headless runs of the engine itself. The one thing it cannot cover is MSVC, which only GitHub has.

`check_ascii.py` is the one that catches a stranger first, so it is worth stating outright: code and
comments are Latin-only, and Cyrillic belongs in documentation. The reasoning is in that script.

---

## Documentation

| Document | What it is |
|---|---|
| [`src/engine/api/README.md`](src/engine/api/README.md) | What the engine and the games promise each other, and what does not belong there |
| [`tools/verify/README.md`](tools/verify/README.md) | The headless bench: what it covers and what it has caught |
| [`third_party/README.md`](third_party/README.md) | Every vendored dependency, its version, and what was changed |

The working documents - the roadmaps, the phase reports, the coding standards,
the upstream survey and the measurements - were in `docs/DF3/` until
21 September 2026, and most of them are in Russian. Since then they live
outside the tree, next to the other two projects' documents, and so do the
session rules that were `CLAUDE.md`; the commit that removed them is the last
record here of what they said. They were out of the tree for a while, on the argument that a
copy of a document is a second source of truth that drifts silently, and the
committed backlog did end up forty kilobytes behind the live one. What settled
it the other way is that a document outside version control has no history at
all: nothing says when a measurement was taken or which commit it describes.

The task registry lives in-tree under `tasks/` (`taskmd`, validated by `tools/registry/taskops.py --check` in `stage_policy`). Everything that has to be true for the code to build or the gates to pass is in the repository; long-form planning docs live outside the repo.

---

## Layout

```
src/core          engine core, .dfscript lexer, .dfw collision
src/asset         .dfw, .dfl, .dfnav, .dfo 2.0, .dfm, KTX2 codecs
src/client        client, hot-reload, input, cgame bridge
src/server        server, savegame (v35)
src/audio         OpenAL Soft + EFX sound system
src/ui/rml        RmlUi 6.3 menus, HUD, console, subtitles
src/platform      SDL3, OpenAL, OS platform layer
src/render/vulkan Vulkan 1.3 PBR renderer, render graph, .dfo/IBL/DoF/Bloom
src/render/common renderer types shared with the engine
src/engine/api    narrow 3-header boundary between engine and gamecode
src/game/common   unified SP gamecode (sim/, cgame/, script/ VM)
src/game/ja, jo   per-game tables and thin game hooks
assets/           built-in RmlUi docs, fonts, shaders, textures, text
tasks/            taskmd registry (m01..m10 + archive/)
tools/            df3convert, df3bake, df3migrate, ci/, verify/, registry/
tests/            84+ C++ unit tests (ctest, ASan/UBSan)
third_party/      vendored dependencies (SDL3, RmlUi, Recast/Detour, etc.)
```

`packaging/windows` is one copy of each resource script. `product.h` there holds the
strings; the engine's no longer differ per game, because the engine no longer
does. There used to be two copies of each script, and because resource scripts
compile only on Windows, both went stale twice without anything failing.

`src/engine/api` is three headers and it is the whole of what the engine may see of a game. It was 13,139
lines through 13 include sites when that was first measured, and `check_interface.py` is what keeps it
from growing back.

---

## Licence

**GPLv2**, without the "or later" clause — inherited from the Raven/Activision release, Quake III
Arena, Quake3e and EternalJK. Any derivative must be GPLv2. See [`LICENSE`](LICENSE).

Lineage of the renderer sources, in order: id Software -> Raven Software -> OpenJK contributors ->
ec-/Quake3e -> kennyalive -> JKSunny -> this project.
