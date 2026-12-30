# Credits and Licence Provenance

Hazard Engine (engine core, Vulkan 1.3 renderer, tools, and newly authored 2026
gameplay systems) is distributed under the **GNU General Public License version 2 only**
(without the "or any later version" clause). See [LICENSE](LICENSE).

Single-player game simulation files in `src/game/sim/` derived from Ritual
Entertainment's Star Trek: Elite Force II 1.10 Mod SDK retain their original
Ritual Entertainment copyright notices (see below).

## Upstream lineage

- **DF3 Engine** -- base engine architecture, native formats (`.dfw`/`.dfl`/`.dfo`/`.dfm`/`.dfnav`/`.dfls`/`.dfscript`), `dffx`, Vulkan 1.3 PBR renderer, RmlUi 6.3, OpenAL Soft, and Jolt Physics integration
- **id Software** -- Quake III Arena engine foundation
- **Raven Software / Activision** -- Jedi Knight II: Jedi Outcast and Jedi Knight: Jedi Academy
- **OpenJK contributors** -- <https://github.com/JACoders/OpenJK> (initial fork base; upstream is
  not tracked)
- **ec- / Quake3e**, **kennyalive**, **JKSunny / EternalJK** -- Vulkan renderer lineage

## Star Trek: Elite Force II 1.10 Mod SDK (`src/game/sim/`)

- **Ritual Entertainment, Inc.** (1998-2003) -- Star Trek: Elite Force II 1.10 Mod SDK /
  UberTools game simulation codebase.
- While Hazard Engine itself is licensed under **GPLv2-only**, the ported single-player
  simulation files in `src/game/sim/` (including files decomposed from the original SDK
  translation units) are derived from the EF2 1.10 SDK and preserve Ritual Entertainment's
  copyright notices alongside 2026 Hazard Engine modifications.
- Newly written 2026 Hazard Engine gameplay modules in `src/game/sim/` (e.g., zero-G,
  hull breach, damage cascade, squad command, phaser modes, weapon overheat, Borg
  adaptation/alcoves, EPS grid, cloak, pattern enhancers, progression, hub schedule/dialogue,
  holodeck, ship deck graph, combat hit pipeline, focus interactables, acting, unified AI,
  and campaign mechanics) are licensed under GPLv2-only.

## Upstream GPLv2-or-later files in `src/`

The files below retain their original upstream "version 2, or (at your option) any later version"
headers verbatim. When linked into Hazard Engine, the combined engine work is distributed under
GPLv2-only. (Note: `src/platform/openal/al_sound.cpp` was rewritten from scratch under GPLv2-only.)

| File | Original author / origin | Licence header |
|---|---|---|
| `src/core/md4.cpp` | Andrew Tridgell (Samba MD4, 1997-1998) | GPLv2 or later |
| `src/platform/sys/con_passive.cpp` | id Software (Quake III Arena, 1999-2005) | GPLv2 or later |
| `src/platform/sys/con_tty.cpp` | id Software (Quake III Arena, 1999-2005) | GPLv2 or later |
| `src/render/vulkan/json.h` | James Canete (2016) | GPLv2 or later |
| `src/render/vulkan/tr_shader.cpp` | id Software (Quake III Arena, 1999-2005) | GPLv2 or later |

## Vendored dependencies (`third_party/`)

Full provenance, versions, and local adjustments are tracked in
[third_party/README.md](third_party/README.md).

| Library | Version | Licence | Purpose |
|---|---|---|---|
| `bc7enc_rdo` (C++ subset) | `b943862` | MIT or Unlicense | BC4/BC5/BC7 offline compression |
| `dr_mp3` | 0.7.4 | Unlicense or MIT-0 | MP3 audio decoding |
| `efsw` | 1.4.1 | MIT | Filesystem watcher for hot reload |
| `JoltPhysics` | v5.7.0 | MIT | Rigid-body physics, ragdolls, debris |
| `libjpeg-turbo` | 2.1.5 | IJG / BSD-3 / zlib | JPEG image decoding (x86_64 NASM SIMD) |
| `libpng` | 1.6.58 | libpng | PNG image decoding |
| `meshoptimizer` | v0.25 | MIT | Offline mesh optimisation and LODs |
| `minizip` | zlib 1.3 | zlib | Zip/pak container access |
| `Recast / Detour` | v1.6.0 | zlib | Navmesh build and runtime pathfinding |
| `stb_vorbis` | 1.22 | MIT or Public Domain | Ogg Vorbis audio decoding |
| `volk` | header 359 | MIT | Vulkan entry-point loader |
| `VulkanMemoryAllocator` | 3.4.0 | MIT | Vulkan GPU memory allocation |
| `zlib` | 1.3 | zlib | Deflate compression |

## Fetched build dependencies (CMake FetchContent)

Pinned at configure time via CMake `FetchContent` (all GPLv2-compatible):

| Library | Version / tag | Licence | Purpose |
|---|---|---|---|
| `SDL3` | `release-3.4.14` | zlib | Windowing, input, Vulkan surface |
| `OpenAL Soft` | `1.24.3` | LGPL-2.0+ | 3D spatial audio and EFX reverb (shared library; Apache-2.0 HRTF excluded) |
| `RmlUi` | `6.3` | MIT | Menus, HUD, console, subtitles |
| `Vulkan-Headers` | `v1.4.359` | Apache-2.0 OR MIT | Vulkan API headers |
