# Credits and Licence Provenance

DF3 Engine is distributed under the **GNU General Public License version 2 only**
(without the "or any later version" clause). See [LICENSE](LICENSE).

## Upstream lineage

- **id Software** -- Quake III Arena engine foundation
- **Raven Software / Activision** -- Jedi Knight II: Jedi Outcast and Jedi Knight: Jedi Academy
- **OpenJK contributors** -- <https://github.com/JACoders/OpenJK> (initial fork base; upstream is
  not tracked)
- **ec- / Quake3e**, **kennyalive**, **JKSunny / EternalJK** -- Vulkan renderer lineage

## Upstream GPLv2-or-later files in `src/`

The files below retain their original upstream "version 2, or (at your option) any later version"
headers verbatim. When linked into DF3 Engine, the combined work is distributed under GPLv2-only.
(Note: `src/platform/openal/al_sound.cpp` was rewritten from scratch under GPLv2-only.)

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
| `gsl-lite` | 0.41.0 | MIT | Span and assertion helpers |
| `JoltPhysics` | v5.7.0 | MIT | Rigid-body physics, ragdolls, debris |
| `libjpeg-turbo` | 2.1.5 | IJG / BSD-3 / zlib | JPEG image decoding |
| `libpng` | 1.6.58 | libpng | PNG image decoding |
| `meshoptimizer` | v0.25 | MIT | Offline mesh optimisation and LODs |
| `minizip` | zlib 1.3 | zlib | Zip container access |
| `Recast / Detour` | v1.6.0 | zlib | Navmesh build and runtime pathfinding |
| `stb_vorbis` | 1.22 | MIT or Public Domain | Ogg/Matroska Vorbis audio decoding |
| `volk` | header 359 | MIT | Vulkan entry-point loader |
| `VulkanMemoryAllocator` | 3.4.0 | MIT | Vulkan GPU memory allocation |
| `zlib` | 1.3 | zlib | Deflate compression |

## Fetched build dependencies (`cmake/`)

Pinned at configure time via CMake FetchContent (all GPLv2-compatible):

| Library | Version / tag | Licence | Purpose |
|---|---|---|---|
| `SDL3` | 3.4.14 | zlib | Windowing, input, Vulkan surface |
| `OpenAL Soft` | 1.24.3 | LGPL-2.0+ | 3D spatial audio and EFX reverb |
| `RmlUi` | 6.3 | MIT | Menus, HUD, console, subtitles |
| `Vulkan-Headers` | v1.4.359 | Apache-2.0 OR MIT | Vulkan API headers |
| `libvpx` | v1.14.1 | BSD-3-Clause | VP9 video decoding (x86_64 NASM SIMD) |
| `nestegg` | `767aab25` | ISC | WebM container demuxing |
