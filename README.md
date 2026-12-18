# DF3 Engine

A single-player engine for **Star Wars Jedi Knight II: Jedi Outcast** and
**Star Wars Jedi Knight: Jedi Academy**, built on Vulkan 1.3 and C++20, for
Windows x64 and Linux x64.

DF3 started from a one-time snapshot of [OpenJK](https://github.com/JACoders/OpenJK)
and does not track upstream. Its Vulkan renderer descends from
[Quake3e](https://github.com/ec-/Quake3e) and [EternalJK](https://github.com/JKSunny/EternalJK).

**A purchased copy of the original games is required and is not provided here.**
The engine reads a migrated data tree built from the player's own copy; none of
those game assets live in this repository.

## Status

| | |
|---|---|
| Games | Jedi Outcast and Jedi Academy from one binary (`df3.x86_64`) and one game library |
| Renderer | Vulkan 1.3 PBR: HDR lightmaps, `.ktx2` IBL, POM, SSS, glass refraction, Bloom, DoF |
| World and models | Native `.dfw` maps, `.dfl` lightmaps, `.dfnav` navmesh, `.dfo 2.0` models |
| Physics and FX | Jolt Physics rigid bodies/ragdolls/debris, `.dfscript` VM and particle effects |
| Audio and video | OpenAL Soft + EFX reverb, WebM VP9/Vorbis and RoQ video playback |
| Interface | RmlUi menus, HUD, weapon wheel, datapad automap (`.dfmap`), subtitles, crawl |
| Verification | Policy scripts, C++ unit tests (`ctest`), and headless Vulkan validation lanes |

## What it is not

- **No multiplayer.** Networking and multiplayer gamecode are removed and will not return.
- **No retail saves, no retail mods, no `.pk3` runtime.** Retail BSP, Ghoul2, MD3, ICARUS,
  StripEd, and original savegames are removed; saves use DF3's own versioned format.
- **No macOS, consoles, WebAssembly, Android, or 32-bit builds.** Only Windows x64 and
  Linux x64 are supported.
- **No OpenGL.** Vulkan 1.3 is required; the legacy renderer and runtime loader are gone.

## Building

Core libraries (SDL3, OpenAL Soft, RmlUi, Vulkan-Headers, libvpx, nestegg) are fetched at
configure time at pinned tags; smaller libraries live under `third_party/`.

### Linux

Packages match the list installed by CI in `.github/workflows/ci.yml`:

```sh
sudo apt-get install -y build-essential cmake ninja-build python3 \
  libjpeg-dev libpng-dev zlib1g-dev libvulkan-dev glslc nasm \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev \
  libxi-dev libxss-dev libxkbcommon-dev libwayland-dev \
  libasound2-dev libpulse-dev
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBuildTests=ON
cmake --build build --parallel
```

The binaries are `build/df3.x86_64` and `build/src/game/df3gamex86_64.so`.
`nasm` is required for `libvpx` VP9 SIMD assembly (and internal `libjpeg-turbo`).
`glslc` compiles the GLSL shaders into `build/assets/shaders.pak`.

### Windows

Visual Studio 2022 or later (x64 C++ workload), Vulkan SDK (`glslc.exe`), and `nasm.exe`
on `PATH` (or via `-DDF3_NASM=<path>`):

```powershell
cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBuildTests=ON
cmake --build build --parallel
```

The binaries are `build\df3.x86_64.exe` and `build\df3gamex86_64.dll`.

### Options

| Option | Default | What it does |
|---|---|---|
| `BuildEngine` | `ON` | Build the engine binary (`df3.x86_64`) |
| `BuildGame` | `ON` | Build the unified SP game library (`df3gamex86_64`) |
| `BuildRdVulkan` | `ON` | Build the Vulkan renderer linked into the engine |
| `BuildTests` | `OFF` | Build C++ unit tests run via `ctest` |
| `BuildConvert` | `ON` | Build `df3convert` (offline asset compiler) |
| `BuildBake` | `ON` | Build `df3bake` (offline HDR lightmap baker) |
| `BuildMigrate` | `ON` | Build `df3migrate` (one-time retail data migrator) |
| `DF3_BUILD_SHADERS` | auto | Compile shaders into `assets/shaders.pak` when `glslc` exists |
| `DF3_WARNINGS_AS_ERRORS` | `OFF` | Enable `-Werror` / `/WX` |
| `DF3_ENABLE_ASAN` | `OFF` | Enable AddressSanitizer (Linux) |
| `DF3_ENABLE_UBSAN` | `OFF` | Enable UndefinedBehaviorSanitizer (Linux) |
| `DF3_ENABLE_TSAN` | `OFF` | Enable ThreadSanitizer (Linux) |

## Running

Game data lives outside git under `data/` beside the executable (or pointed to with
`+set fs_basepath <dir>`), organised into `data/shared/`, `data/ja/`, and `data/jo/`.
Each game directory carries a `game.dfscript` manifest so the engine discovers installed
games automatically:

```sh
build/df3.x86_64
build/df3.x86_64 +set com_game ja
build/df3.x86_64 +set com_game jo
```

With one game present it starts directly; with both present it opens the in-process game
picker. Saves and settings are stored under the user home path (`+set fs_homepath <dir>`
overrides it).

## Verifying a change

```sh
tools/ci/local.sh policy
tools/ci/local.sh policy release tests smoke smokejo
```

`tools/ci/local.sh` runs the same policy scripts, builds, unit tests, and headless
verification lanes that CI runs; `policy` takes roughly 15 seconds, and a typical smoke
pass takes a few minutes. Each policy rule lives in the header comment of its script under
`tools/ci/`. See [tools/verify/README.md](tools/verify/README.md) for the headless bench.

## Layout

```
assets/           Built-in shaders, fonts, icons, textures, text packs, and RmlUi documents
cmake/            CMake dependency modules and helper scripts
games/            In-tree game manifests (game.dfscript), UI packs, and campaign data
packaging/        Windows application icons and version resource scripts
src/              Engine and gamecode, one directory per layer
  asset/          Binary asset codecs (.dfw, .dfl, .dfls, .dfm, .dfo, .dfnav, .dfmap, WebM)
  audio/          OpenAL mixer, music, ambient sets, and codecs
  client/         Client loop, input, cinematics, hot reload, cgame bridge
  core/           Common types, cvars, VFS, job pool, profiler, .dfscript, collision
  dffx/           Native .dfscript particle and beam effects engine
  engine/         Narrow API boundary between engine and game library (src/engine/api/)
  game/           Unified single-player gamecode (common/sim, common/cgame, common/script)
  physics/        Jolt Physics world, collision meshes, props, ragdolls, debris
  platform/       SDL3 window/input, OpenAL backend, OS entry points
  render/         Vulkan 1.3 PBR renderer (vulkan/) and shared renderer types (common/)
  server/         Local single-player server, snapshots, and versioned savegames
  ui/             RmlUi 6.3 frontend screens, HUD, datapad, console, and subtitles
tasks/            In-tree taskmd registry
tests/            C++ unit tests and fuzz targets (ctest)
third_party/      Vendored third-party libraries
tools/            Offline tools (convert/, bake/, migrate/) and CI/bench scripts (ci/, verify/)
```

## Documentation

| Document | What it covers |
|---|---|
| [src/engine/api/README.md](src/engine/api/README.md) | Engine-to-game API contract |
| [tools/verify/README.md](tools/verify/README.md) | Headless Vulkan bench and smoke lanes |
| [third_party/README.md](third_party/README.md) | Vendored/fetched dependencies and licences |

## Licence and credit

GPLv2 only, without the "or later" clause; see [LICENSE](LICENSE). Upstream authorship,
per-file provenance, and third-party licences are listed in [CREDITS.md](CREDITS.md).

Upstream fork base: <https://github.com/JACoders/OpenJK>
