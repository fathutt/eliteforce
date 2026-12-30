# Hazard Engine

A unified single-player Vulkan 1.3 / C++20 engine for the **Star Trek: Elite Force**
duology -- **Star Trek: Voyager -- Elite Force** (Season 1) and **Star Trek: Elite Force II**
(Season 2) -- for Windows x64 and Linux x64.

Hazard Engine descends from the DF3 Engine architecture (rooted in OpenJK / Quake3e /
EternalJK Vulkan) combined with a 64-bit single-player port of the Ritual Entertainment
UberTools / EF2 1.10 game SDK.

**Purchased copies of the original games are required and are not provided here.**
The engine reads a migrated retail-free data tree built from the player's own copies; no
retail assets live in this repository.

## Overview

| | |
|---|---|
| Campaigns | 20 stitched worlds -- Season 1 (*USS Voyager*, 9 episodes + Virtual Voyager hub) and Season 2 (*USS Enterprise-E*, 9 episodes + Enterprise-E hub) from one binary (`hazard` / `hazard.exe`) |
| Renderer | Vulkan 1.3 PBR: HDR `.dfl` lightmaps, `.ktx2` IBL, POM, SSS, refraction glass, Bloom, DoF, GTAO, volumetric height fog, light cookies, orbital sky & warp starfield |
| World & models | Native `.dfw` stitched worlds, `.dfl` lightmaps, `.dfnav` Recast/Detour navmesh, `.dfo 2.0` skeletal/rigid models with `.dfls` facial lip-sync |
| Physics & FX | Jolt Physics rigid bodies, cosmetic ragdolls, explosion debris; GPU-instanced `dffx` particle/beam runtime and `.dfscript` manifests |
| Audio & cinematics | OpenAL Soft + EFX reverb, ambient sound sets, dynamic music; engine-driven 3D cinematics (`cin_timeline`, `space_cin`) |
| Interface | RmlUi 6.3 menus, right-eye monocle visor HUD, diegetic PADD/tricorder, subtitles, episode cards, UTF-8 developer console |
| Verification | Policy gates (`tools/ci/`), 169+ C++ unit tests (`ctest`), and headless Vulkan validation harnesses |

## Scope

- **Single-player only.** Multiplayer (Holomatch), networking, and retail mods/saves are
  out of scope and removed.
- **Retail-free runtime.** Original `.pk3`, `.bsp`, `.tik`, `.skb`/`.ska`, and Ghoul2
  runtime loaders are retired; everything loads from native `.dfw`/`.dfl`/`.dfo`/`.dfm`/`.dfnav`/`.dfls`/`.dfscript` data.
- **64-bit Vulkan 1.3 only.** Windows x64 and Linux x64; no OpenGL backend.

## Building

Core libraries (`SDL3`, `OpenAL Soft`, `RmlUi 6.3`, `Vulkan-Headers`) are fetched
at configure time at pinned tags via CMake `FetchContent`; `JoltPhysics`, `Recast/Detour`,
`minizip`, `volk`, `VMA`, `efsw`, `meshoptimizer`, `bc7enc_rdo`, and bundled image/audio
codecs (`libjpeg-turbo`, `libpng`, `zlib`, `dr_mp3`, `stb_vorbis`) live under `third_party/`.

### Linux (Clang + Ninja)

```sh
CC=clang CXX=clang++ cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBuildTests=ON
cmake --build build --parallel
```

Produces `build/hazard` (single unified executable with statically linked game module),
plus offline tools `build/df3convert`, `build/df3bake`, and `build/df3migrate`.
Requires `glslc` (for `assets/shaders.pak`); `nasm` is required when building the bundled
`libjpeg-turbo` SIMD (`-DUseInternalJPEG=ON`).

### Windows (MSVC + Ninja)

From an x64 Native Tools Command Prompt with Vulkan SDK (`glslc.exe`) and `nasm.exe`
(required for bundled `libjpeg-turbo` SIMD) on `PATH`:

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBuildTests=OFF
cmake --build build --parallel
```

Produces `build\hazard.exe`, `build\OpenAL32.dll`, `build\df3convert.exe`, and `build\df3bake.exe`.

### CMake Options

| Option | Default | Description |
|---|---|---|
| `BuildEngine` | `ON` | Build the engine executable (`hazard` / `hazard.exe`) |
| `BuildGame` | `ON` | Build the unified client game static library (`hazard_cgame`) |
| `BuildRdVulkan` | `ON` | Build the Vulkan 1.3 renderer |
| `BuildTests` | `OFF` | Build C++ unit tests run via `ctest` |
| `BuildConvert` | `ON` | Build `df3convert` (offline asset compiler) |
| `BuildBake` | `ON` | Build `df3bake` (offline HDR lightmap baker) |
| `BuildMigrate` | `ON` | Build `df3migrate` (Linux one-time retail migrator) |
| `DF3_BUILD_SHADERS` | auto | Compile GLSL shaders into `assets/shaders.pak` when `glslc` is available |
| `DF3_WARNINGS_AS_ERRORS` | `OFF` | Enable `-Werror` / `/WX` |
| `DF3_ENABLE_ASAN` / `UBSAN` / `TSAN` | `OFF` | Enable sanitizers (Linux) |

## Running

Migrated game data lives outside git under `data/` beside the executable (or pointed to with
`+set fs_basepath <dir>`), organised into `data/shared/`, `data/ef1/`, and `data/ef2/`.
Each campaign carries a `game.dfscript` and `campaign.dfscript` manifest:

```sh
build/hazard +set fs_basepath /path/to/root
build/hazard +set fs_basepath /path/to/root +set com_game ef1
build/hazard +set fs_basepath /path/to/root +set com_game ef2
```

Saves and settings are stored under the user home path (`+set fs_homepath <dir>` overrides it).

## Repository Layout

```
assets/           Built-in GLSL shaders, fonts, icons, textures, text packs, and RmlUi documents
games/            Campaign manifests (ef1/, ef2/, shared/: game.dfscript, campaign.dfscript, hub_schedule.dfscript)
src/asset/        Native binary format codecs (.dfw, .dfl, .dfo, .dfm, .dfmap, .dfnav, .dfls, .ktx2, cin_timeline, space_cin)
src/audio/        Mixer, ambient sound sets, dynamic music
src/client/       Client loop, input, keybinds, UTF-8 console, hot-reload, in-engine cinematics
src/core/         VFS, cvars, commands, collision, jobs, campaign config, dfscript parser
src/dffx/         Engine-agnostic particle/beam/effect runtime
src/engine/api/   Engine-to-game API headers (cg_public.h, datapad.h, hud.h, ui_public.h)
src/game/cgame/   Unified client game (camera director, animation/Foot+Arm IK, diegetic HUD, FX host, ragdolls)
src/game/sim/     64-bit single-player simulation & Morpheus script VM (hazard_game)
src/physics/      Jolt Physics wrapper (hz_physics: rigid bodies, ragdolls, debris pool)
src/platform/     SDL3 window/input, OpenAL Soft backend, OS layer
src/render/       Vulkan 1.3 PBR renderer & shared renderer types
src/server/       In-process single-player server host (sv_engine, hz_server, hz_world_col)
src/ui/rml/       RmlUi 6.3 menus, HUD, console, automap, weapon wheel, model preview
tests/            C++ unit tests (ctest)
tools/            Asset conversion, baking, migration, CI gates, verification harnesses
```

## License

Hazard Engine core, renderer, tools, and newly authored 2026 gameplay modules are licensed
under **GNU General Public License version 2 only (GPLv2-only)**, matching the OpenJK /
id Tech 3 heritage. Ported single-player simulation files in `src/game/sim/` are derived from
Ritual Entertainment's Star Trek: Elite Force II 1.10 Mod SDK and retain their original
Ritual Entertainment copyright notices. Full provenance and third-party attributions are
listed in [CREDITS.md](CREDITS.md).
