# Hazard Engine — Technical Port Notes & Progress

Рабочий технический справочник по форматам, архитектуре и истории портирования **Hazard Engine** (в пару к `SCOPE.md`).
Актуализировано под текущую архитектуру **Hazard Engine** (`main`, единый бинарь `hazard` / `hazard.exe`, `src/game/sim/`, `.ktx2` + `.dfscript`, 20 сшитых миров EF1+EF2, обновлённый `SCOPE.md` от 29.12).

---

## 1. Статус по этапам

| Этап | Статус | Что сделано и проверено |
|---|---|---|
| **M1 — PoC BSP + рендер** | ✅ Готов | `EF2!` v20 BSP + DXT3 `.dds` + `.shader` → `.dfw`/`.dfl`/`.dfm`/`.png` (позже мигрированы в `.ktx2`). Первая карта `m1l1a-borg_sphere` отрендерена в Vulkan вместе с Borg Drone и Munro (исторический прототип `df3.x86_64`, ныне единый бинарь `hazard` / `hazard.exe`). |
| **M2.1–M2.2 — TIKI/SKB/SKM/SKA/TAN + липсинк** | ✅ Готов | Полный конвертер `tools/migrate/ef2_model.cpp`: `.skb`/`.skm`/`.ska` и `.tan` v2 → `.dfo 2.0` (`SKIN`/`SUBT`/`SKEL`/`MRPH`/`PNTS`/`DF3C`) + чистые `.dfscript`, лицевые `expressions`, `.lip`/`.vlp` → `.dfls` (`2 946 .lip + 2 530 .vlp = 5 476` треков, `failed=0`). |
| **M2.3 — Полный прогон корпуса EF2 + Ritual-шейдеры** | ✅ Готов | `ef2-models`: из `2 093` `.tik` → `672` SKB + `1 118` TAN + `28` standalone `.tan` = **`1 818/1 818` `.dfo` валидны** (`dfoFail=0`, `dfscriptFail=0`, `failed=0`), `2 583` клипа `.ska`, `13 993` morphs, `5 594` expressions, `835` `.dfm`. `ef2-shaders`: **`74/74` файлов, `3 327/3 327` материалов, `loadFail=0`, `warnings=0`** в движковом `df3::dfm::Load`. |
| **M3.1 — 64-bit SP `fgame` EF2 1.10 → `src/game/sim/`** | ✅ Готов | Чистый SP-срез Ritual EF2 1.10 перенесён в `src/game/sim/` (`hazard_game`, статически/объектно слинкован в `hazard` / `hazard.exe`), переведён на чистый C++20 (`0` `.c` файлов, `0` предупреждений Clang `-Wall -Wextra` и MSVC `/W3`), декомпозирован до ≤ 2 500 LOC/файл (`GAME-01..GAME-11`) со строгой двусторонней изоляцией слоёв (`layering_baseline.txt` = `0`). |
| **M3.2 — Нативная подсистема моделей `.dfo` + `.dfscript`** | ✅ Готов | `DF3C v2` (totalDelta + per-frame bounds/radius/delta), расширенный экспорт `.dfscript` (`init_server`/`init_client`, `aliases`, индексированные `animations` с флагами/весами/фрейм-командами и многострочными `(...)`), нативный реестр `src/asset/dfo_model_def.{h,cpp}` (`Tag_OrientationEx`, `AliasList`, морфы/выражения/команды). Все `1 790/1 790` моделей EF2 и `2 583/2 583` клипа `DF3C v2` проверены под ASan/UBSan (`0` ошибок). |
| **M3.3 — Пересадка движка на EF2 + удаление JA-кода** | ✅ Готов | Модуль симуляции (`src/game/sim/`, `hazard_game`), изолированный `hazard_server_host` (`hz_world_col.{h,cpp}` + `hz_server.{h,cpp}` `HazardServer` ~140 `gi.*` + `.dfw` коллизии/area-порталы + `.dfnav` Recast/Detour через `gi.Nav_FindPath` + x64 фикс `Archiver::ArchiveSafePointer`), прямой мост `src/server/sv_engine.cpp`, нативный клиент `src/game/cgame/` (`hazard_cgame`), плюс `hz_physics` (Jolt Physics). Легаси OpenJK/JA/Ghoul2 и WebM/VP9 полностью снесены. |
| **M4–M6 — `cgame`, RmlUi HUD, EF1 + EF2 кампании** | ✅ Готов | Полноценный `src/game/cgame/` (TNG-режиссёр камер, `CharacterPoseStack` с Foot/Arm IK, актёрка NPC, FACS/липсинк, GPU-инстансированный `dffx` + `EnergyBeam`, Jolt ragdolls/debris), диегетический интерфейс RmlUi 6.3 (правый монокль-визор HUD, трикодер, PADD, колесо оружия, субтитры), перенос EF1 (`.md3`/`.mdr`, `.ibi`→`.dfscript`, единый масштаб EF2 `1.45×`) и перегон всех текстур обеих игр в `.ktx2`. |
| **M7–M8 — 20 сшитых миров, механики и полировка** | 🔄 В работе (полировка) | Обе кампании собраны в **20 бесшовных сшитых миров** (`games/ef1/campaign.dfscript`: Сезон 1 *USS Voyager* — 9 эпизодов + хаб `uss_voyager`; `games/ef2/campaign.dfscript`: Сезон 2 *USS Enterprise-E* — 9 эпизодов + хаб `uss_enterprise_e`), раскатаны механики Hazard Engine (Zero-G/ходьба по стенам, пробоины корпуса, процедурные повреждения, командная система отряда, адаптация Боргов, EPS, маскировка, прогрессия, живые хабы, голопалуба, 4-слойный ИИ, биомные LUT и варп-звёздное поле). В открытой очереди остаются ассет-задачи владельца (реставрация озвучки `AUDIO-01`, анимации `ANIM-02`) и финальная полировка. |

---

## 2. Ключевые договорённости (в паре с `SCOPE.md`)

1. **Никаких старых расширений в именах новых файлов:**
   - `model_name.dfscript` (НЕ `model_name.tik.dfscript`)
   - `idle.dfo` (НЕ `idle.ska.dfo`)
   - `chang_abouttime.dfls` (НЕ `chang_abouttime.lip.dfls`)
   - Пути приводятся к singular-схеме (`model/`, `texture/`, `level/`, `light/`, `lipsync/`).
   - Все текстуры обеих игр хранятся в `.ktx2`, все скрипты/ИИ/камеры/катсцены/таблицы кампаний — в `.dfscript` (0 `.pk3` и 0 `.webm` в рантайме).
2. **Модернизация движка напрямую, без двойных прослоек:**
   - Проект самостоятельный (`https://github.com/fathutt/hazardengine.git`), `src/server/`, `src/client/`, `src/engine/api/` и `src/game/sim/` развиваются напрямую под Hazard Engine без обёрток-переводчиков и JA/Ghoul2-наследия.
3. **Скоуп графики, арта и механик (актуализировано по `SCOPE.md` от 29.12):**
   - Прежний жёсткий потолок по креативному и геймплейному скоупу **снят**: разрешены ручной PBR-арт, ремоделинг, переанимация, редизайн UI/HUD, офлайн-реставрация/озвучка и новые игровые механики (физика пропов, разрушаемость, невесомость, тактические системы Star Trek, 20 сшитых миров с каноничными 3D-хабами).
   - Неприкосновенные границы: **только single-player** (без Holomatch MP, ретейл-модов, `.pk3` в рантайме и старых ретейл-сейвов), **GPLv2-only** для кода движка (при честном сохранении копирайтов Ritual Entertainment на производных файлах EF2 1.10 SDK в `src/game/sim/`), и строгий вынос ретейла/`data/` за пределы git.

---

## 3. Сборка и команды `df3migrate`

### Сборка (Linux Clang + Ninja)
```bash
CC=clang CXX=clang++ cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBuildTests=ON -DBuildBake=ON -DBuildMigrate=ON

# Основной бинарь (включает статически слинкованные hazard_game и hazard_cgame):
cmake --build build --target hazard -j
# Офлайн-инструменты:
cmake --build build --target df3convert df3bake df3migrate -j
```
Мигрированные данные лежат вне git в `data/{shared,ef1,ef2}` (указываются через `+set fs_basepath <dir>` и `+set com_game ef1|ef2`).

### Подкоманды `df3migrate` (офлайн-миграция ретейла EF2/EF1)
```bash
# 1. Конвертация карты EF2 -> .dfw / .dfl / .dfm / .ktx2 + game.dfscript
./build/df3migrate ef2-map \
  --retail <EF2_BASE_DIR> --map m1l1a-borg_sphere --out-data <DATA_EF2_DIR>

# 2. Конвертация одной .tik модели
./build/df3migrate ef2-model \
  --retail <EF2_BASE_DIR> --tik models/char/hazardteam_munro-voyager.tik \
  --out-data <DATA_EF2_DIR> --clips 0

# 3. Пакетная конвертация ВСЕХ моделей (2093 .tik + 506 .tan + 3473 .ska) с валидацией dfo_df3 + dfscript
./build/df3migrate ef2-models \
  --retail <EF2_BASE_DIR> --out-data <DATA_EF2_DIR> [--skip-textures] [--prefix models/char/]

# 4. Проверка/конвертация ВСЕХ 74 .shader файлов EF2 через реальный df3::dfm::Load
./build/df3migrate ef2-shaders \
  --retail <EF2_BASE_DIR> [--out-data <DATA_EF2_DIR>] [--dry-run]

# 5. Пакетная конвертация ВСЕХ .lip / .vlp -> .dfls
./build/df3migrate ef2-lipsync \
  --retail <EF2_BASE_DIR> --out-data <DATA_EF2_DIR>
```

---

## 4. Проверенные бинарные спеки форматов EF2 (грабли, которые уже решены)

- **Retail-корпус EF2 (`base/*.pk3`):** `84` карты (`EF2!` v20), `5 871` `.dds` (**100% DXT3 / BC2**), `74` `.shader`, `2 093` `.tik`, `259` `.skb`, `134` `.skm`, `3 473` `.ska`, `506` `.tan`, `2 946` `.lip`, `5 207` `.vlp`, `5 432` `.mp3`, `1 513` `.wav`, `252` `.scr` (Morpheus), `280` `.st` (AI state machines), `202` `.urc` (UI).
- **`EF2!` v20 BSP (`tools/migrate/bsp_level.cpp`):**
  - 12B заголовок (`'EF2!'`, `20`, `checksum`) + 30 lumps.
  - `dshader_t` = 76B; `drawVert_t` = 48B (`xyz@0, uv0@12, nrm@20, col@32, lod@36, uv1@40`); `dsurface_t` = 132B (`lightmapNum@28, patchW@96, patchH@100`).
  - **Порядок полей перевёрнут относительно RBSP:** `dbrushside_t` = 8B (`shaderNum@0, planeNum@4`), `dbrush_t` = 12B (`numSides@0, firstSide@4, shaderNum@8`).
  - `SURF_NODRAW = 1<<7`, `SURF_SKY = 1<<2`.
  - В PoC для видимости без EF2 door-порталов выставляется `leaf.area = 0`, а `script_object` мапится в `func_static` (в M3.3 реальные `script_object` и area-порталы будет обслуживать сам `fgame`).
- **`.skb` (`'SKL '` v4) + `.skm` (`'MRPH'` v2) + `.ska` (`'SKAN'` v4) (`tools/migrate/ef2_model.cpp`):**
  - SKB хранит MD5-стиль bone-local vertex offsets без bind-позы; bind-поза реконструируется из кадра 0 опорного `idle.ska` (или первого доступного `.ska`).
  - SKA каналы: stride `36B` (`4B float baseLen` + `32B name`); frame stride = `40 + numBones * 16`.
  - **Критично:** `TIKI_SKAN_QUAT_SCALE = 1 / 32767.0f`, **`TIKI_SKAN_OFFSET_SCALE = 1 / 63.0f`** (НЕ `64`!).
  - **Критично:** EF2 использует row-vector `localQuat * parentQuat`, DF3 — column-vector. Сопряжение `(-x, -y, -z, +w)` даёт 100% точное совпадение иерархии.
  - Клипы `.ska -> .dfo` экспортируются самодостаточно по всем `ska.boneNames` — `dfo_anim::ClipBinding` в DF3 биндит треки строго по именам костей.
  - `.skm` `ofsVertMap` отображает разбитые SKB-вершины на Max-индексы; дублирующиеся имена морфов в одном меше (3 модели `hazardteam_*redshirt2`) дедуплицируются.
  - В `.tik` короткие имена шейдеров (`lev-head`, `stx-fem-cloth`) ищутся сначала глобально в `shaders/*.shader`, и только потом склеиваются с `texturepath`/`path`. Для `romulan_stx-female*.tik` предусмотрен fallback `skelmodel` по `seenTexPaths`.
- **`.tan` (`'TAN '` v2):**
  - 176B header, 68B frames (`scale@0x18, offset@0x24`), 104B surfaces, 8B `tanXyzNormal_t` (`uint16[3]` + lat/lng `uint16`), tags stride `64 + numFrames * 48`. Кадры `1..N` с реальным смещением выгружаются в `MRPH v1`.
- **Ritual `.shader` (`tools/migrate/material.cpp`):**
  - Условные блоки вычисляются для современного пайплайна: `novertexlight/mtex/detail = true`, `vertexlight/nodetail/no_mtex/nomtex = false`.
  - `nextbundle` внутри стадии сохраняет первичный `map` и отбрасывает хвост второго TMU-бандла (иначе вторая `map` затирала основную текстуру консоли).
  - Поддержаны все 31 тип Ritual-директив (`rgbGen default/constant/global/fromentity/fromclient/colorwave/add`, `alphaGen constant/global/fromentity/fromclient/forcedalpha/viewdot/oneminusviewdot`, `tcGen angle_based_environment/vector`, `alphaFunc gt128`, `nodepthtest`, `nofog`, `portalsky`, `surfacecolor`, `spritegen`).

---

## 5. Модуль симуляции `src/game/sim/` (`hazard_game`, бывший `src/game/ef2/`)

### Архитектурные инварианты x64 и C++20
- Исходный SP-срез Ritual EF2 1.10 перенесён из временного `src/game/ef2/` (`ef2_fgame`) в `src/game/sim/` (`hazard_game`), полностью очищен от MP/BotLib и `ef2_sp_stubs.cpp`, переведён на C++20 (`0` `.c` файлов, `0` предупреждений Clang `-Wall -Wextra` и MSVC `/W3`) и декомпозирован до ≤ 2 500 LOC/файл.
- Ключевые x64-инварианты:
  - `str.h`: `reinterpret_cast<uintptr_t>` вместо `unsigned int`; укреплённые `str` и `Container<T>` с глубоким копированием, `noexcept` move и проверками границ.
  - Математика и строки унифицированы с `src/core/` (в т. ч. `Q_rsqrt` через `1.0f / sqrtf(number)`, детерминированный `PCG32` вместо `rand()`/`srand()`).
  - `class.cpp`: `Class::operator new` / `delete` выровнены до 16 байт для SSE на x86_64 с null-guard; `SafePtr` поддерживает `const SafePtr<U>&` сравнения и `noexcept` move.
  - Morpheus VM (`program.h` / `interpreter.cpp`) и `Archiver` (`archive.h`) работают через целочисленные индексы `entnum + 1`, `std::bit_cast`/`memcpy`, типизированный формат `ARCHIVE_USE_TYPES` и fixup-таблицы `std::unordered_map` без сырых указателей на диске/в стеке.

### Карта ~`140` уникальных SP `gi.*` вызовов из `src/game/sim/` (реализованы в `HazardServer`)
1. **Core / Cvars / Cmds / Alloc (~19):** `Printf`, `DPrintf`, `WPrintf`, `WDPrintf`, `DebugPrintf`, `Error`, `cvar`, `cvar_get`, `cvar_set`, `Cvar_VariableIntegerValue`, `AddCommand`, `argc`, `argv`, `args`, `SendConsoleCommand`, `Milliseconds`, `Malloc`, `Free`, `CalcCRC`. → напрямую в `src/core/`.
2. **VFS / Localization (~12):** `FS_ReadFile`, `FS_FreeFile`, `FS_Exists`, `FS_FOpenFileWrite`, `FS_FCloseFile`, `FS_Write`, `FS_WriteFile`, `FS_FSeek`, `FS_FTell`, `FS_Flush`, `LocalizeFilePath`, `GetArchiveFileName`. → напрямую в `FS_*`.
3. **World / Collision / PVS (~15):** `LocateGameData`, `linkentity`, `unlinkentity`, `trace`, `fulltrace`, `ClipToEntity`, `pointcontents`, `pointbrushnum`, `AreaEntities`, `BoxEdicts`, `inPVS`, `AreasConnected`, `AdjustAreaPortalState`, `setmodel`, `setviewmodel`. → напрямую в `cm_dfw` / `hz_world_col` / `src/server/`.
4. **Configstrings / World FX / Missions / Tricorder (~28):** `setConfigstring`, `getConfigstring`, `SendServerCommand`, `GetNumFreeReliableServerCommands`, `centerprintf`, `locationprintf`, `isClientActive`, `getUserinfo`, `setUserinfo`, `*index` (6), `SetLightStyle`, `SetDynamicLight*`, `SetFarPlane`, `SetSkyPortal`, `SetTimeScale`, `SetWeatherInfo`, `SetWind*`, `GetLightingGroup`, `GetLevelDefs`, `areSublevels`, `ProcessLoadingScreen`, `SR_LoadLevelStrings`, `MI_GetIndexFromName`, `MObjective_*` (9), `GetViewMode*` (5).
5. **Audio (3):** `Sound`, `StopSound`, `SoundLength` → OpenAL Soft (`src/audio/`).
6. **Модели / Анимации / Морфы / Алиасы (~45):** `IsModel`, `NameForNum`, `NumAnims/Surfaces/Tags/Morphs`, `InitCommands`, `CalculateBounds`, `TIKI_CacheAnim`, `Anim_*` (9), `Frame_*` (4), `Surface_*` (2), `Morph_*` (2), `GetExpression`, `GetNextMorphTarget`, `Tag_*` (4), `Bone_GetParentNum`, `Alias_*` (8), `GlobalAlias_*` (2) → нативный **`src/asset/dfo_model_def.h/.cpp`** поверх `.dfo 2.0` + `.dfscript`.
7. **Dev-only no-op (3):** `TikiLoadFromTS`, `ToolServerGetData`, `failedcondition`.

### Реализованная траектория M3.2 → M4+ (историческая справка)
- **M3.2:** расширен экспорт `.dfscript` (`init_server`/`init_client`, `anim` метаданные, per-frame `bounds`/`delta` в `DF3C`, `aliascache`) и написан нативный реестр моделей `src/asset/dfo_model_def.{h,cpp}`.
- **M3.3:** `src/engine/api/` и `src/server/` переписаны напрямую под EF2, снесён старый JA-код, подключены `cm_dfw` + `.dfnav` (Recast/Detour) + `dfo_model_def`.
- **M4–M7:** построены нативный `src/game/cgame/`, GPU `dffx`, диегетический RmlUi 6.3 HUD/трикодер/PADD, перенос EF1 и сшивка всех 20 миров дилогии; актуальный трекинг задач ведётся в `tasks/` (`python3 tools/registry/taskops.py --check`).
