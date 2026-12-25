# Elite Force Engine — Technical Port Notes & Progress

Рабочий технический справочник для продолжения разработки (в пару к `SCOPE.md`).
Зафиксировано по состоянию на коммит `2365808a` (`main` поверх `df3engine` `upstream/main` `d6f4994d`).

---

## 1. Текущий статус по этапам

| Этап | Статус | Что сделано и проверено |
|---|---|---|
| **M1 — PoC BSP + рендер** | ✅ Готов | `EF2!` v20 BSP + DXT3 `.dds` + `.shader` → `.dfw`/`.dfl`/`.dfm`/`.png`. Первая карта `m1l1a-borg_sphere` (50 лайтмапов, 95 `.dfm`, 210 `.png`) отрендерена в Vulkan (`df3.x86_64`) вместе с Borg Drone и Munro. |
| **M2.1–M2.2 — TIKI/SKB/SKM/SKA/TAN + липсинк** | ✅ Готов | Полный конвертер `tools/migrate/ef2_model.cpp`: `.skb`/`.skm`/`.ska` и `.tan` v2 → `.dfo 2.0` (`SKIN`/`SUBT`/`SKEL`/`MRPH`/`PNTS`/`DF3C`) + чистые `.dfscript`, лицевые `expressions`, `.lip`/`.vlp` → `.dfls` (`2 946 .lip + 2 530 .vlp = 5 476` треков, `failed=0`). |
| **M2.3 — Полный прогон корпуса EF2 + Ritual-шейдеры** | ✅ Готов | `ef2-models`: из `2 093` `.tik` → `672` SKB + `1 118` TAN + `28` standalone `.tan` = **`1 818/1 818` `.dfo` валидны** (`dfoFail=0`, `dfscriptFail=0`, `failed=0`), `2 583` клипа `.ska`, `13 993` morphs, `5 594` expressions, `835` `.dfm`, `1 468` `.png`. `ef2-shaders`: **`74/74` файлов, `3 327/3 327` материалов, `loadFail=0`, `warnings=0`** в движковом `df3::dfm::Load`. |
| **M3.1 — 64-bit SP `fgame` EF2 1.10** | ✅ Готов | Чистый ванильный SP-срез Ritual EF2 1.10 (`143` файла в `src/game/ef2/`, вырезано `17` MP/BotLib файлов, закрыто `ef2_sp_stubs.cpp`). Собирается в `libef2_fgame.a` (C++20 x86_64), проходит `--whole-archive` линковку с `0` undefined и живой вызов `GetGameAPI` (`api=4, gentitySize=888`). |
| **M3.2 — Нативная подсистема моделей `.dfo` + `.dfscript`** | ✅ Готов | `DF3C v2` (totalDelta + per-frame bounds/radius/delta), расширенный экспорт `.dfscript` (`init_server`/`init_client`, `aliases`, индексированные `animations` с флагами/весами/фрейм-командами и многострочными `(...)`), нативный реестр `src/asset/dfo_model_def.{h,cpp}` (`Tag_OrientationEx`, `AliasList`, морфы/выражения/команды). Все `1 790/1 790` моделей EF2 и `2 583/2 583` клипа `DF3C v2` проверены под ASan/UBSan (`0` ошибок). |
| **M3.3 — Пересадка движка на EF2 + удаление JA-кода** | ✅ Готов | `ef2_fgame` переведён в `SHARED` (`libef2_fgame.so` экспортирует только `GetGameAPI`), добавлен `ef2_server_host` (`ef2_world_col.{h,cpp}` + `ef2_server.{h,cpp}` ~140 `gi.*` + `.dfw` коллизии/area-порталы + `.dfnav` Recast/Detour через `gi.Nav_FindPath` в `FollowNodePath::SetPath` + x64 фикс `Archiver::ArchiveSafePointer`), прямой мост `src/server/sv_ef2_engine.cpp` и базовый нативный клиент `src/game/ef2_cgame/cg_main.cpp`. Вычищен весь JA/JO-геймкод (`src/game/common/`, старый `src/server/sv_*.cpp`, `force_floor`/`force_side`, 10 устаревших JO/JA CI-гейтов и 19 JO/JA-тестов). Живой прогон `m1l1a-borg_sphere` в `ef2_server_test` (200+50 тиков + `WriteLevel`/`ReadLevel`) и в самом `df3.x86_64` (`--null-gpu`, exit 0). |
| **M4 — `cgame` EF2 + RmlUi 1-к-1 + срез Borg Sphere** | 🔜 Следующий | Достроить `src/game/ef2_cgame/` (оружие от 1-го лица, скелетная анимация/теги/морфы/липсинк, камера, трикодер viewmodes, `dffx`), 1-к-1 порт ретейловых SP-экранов/HUD/трикодера EF2 (`.urc`) на RmlUi 6.3 и сквозное прохождение миссии `m1l1a-borg_sphere` в Vulkan. |

---

## 2. Ключевые договорённости (кроме `SCOPE.md`)

1. **Никаких старых расширений в именах новых файлов:**
   - `model_name.dfscript` (НЕ `model_name.tik.dfscript`)
   - `idle.dfo` (НЕ `idle.ska.dfo`)
   - `chang_abouttime.dfls` (НЕ `chang_abouttime.lip.dfls`)
   - Пути приводятся к singular-схеме DF3 (`model/`, `texture/`, `level/`, `light/`, `lipsync/`).
2. **Модернизация движка напрямую, без двойных прослоек:**
   - Проект самостоятельный (`https://github.com/fathutt/eliteforce.git`), поэтому после M3.2 переписываем `src/server/`, `src/client/`, `src/engine/api/` напрямую под EF2 и убираем лишнее JA-наследие вместо обёрток-переводчиков.
3. **Лёгкий авто-PBR (Фаза 2):**
   - Ручной PBR-арт запрещён (`SCOPE.md`), но в Фазе 2 допустим лёгкий офлайн-генератор PBR-параметров/карт по правилам и эвристикам поверх готовых `.dfm`/`.png`.

---

## 3. Сборка и команды `df3migrate`

### Быстрая сборка
```bash
cmake -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DBuildTests=OFF -DBuildBake=OFF -DBuildMigrate=ON

cmake --build build --target df3migrate ef2_fgame -j
# Полный движок (после переезда/при тесте рендера):
cmake --build build --target df3.x86_64 df3convert -j
```
*(Если нужно подтянуть апдейт базового движка: `git remote add upstream https://github.com/fathutt/df3engine.git`.)*

### Готовые подкоманды `df3migrate`
```bash
# 1. Конвертация карты EF2 -> .dfw / .dfl / .dfm / .png + game.dfscript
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

## 5. `fgame` EF2 (`src/game/ef2/`) — итоги M3.1 и карта M3.2–M3.3

### Что уже сделано в `src/game/ef2/`
- Импортирован чистый SP-срез Ritual EF2 1.10 (`138` SP `.cpp/.c` + `4` `shared/qcommon/*.cpp` + `ef2_sp_stubs.cpp` + `exec/gamedefs.h`).
- Отброшены `17` MP/BotLib файлов (`ai_chat..ai_vcmd`, `g_bot`, `mp_*`).
- Обезврежены x64-баги:
  - `game/str.h`: `reinterpret_cast<uintptr_t>` вместо `unsigned int`.
  - `game/q_math.c`: `Q_rsqrt` переведён с `*(long*)&y` (UB на 64-bit Linux!) на `1.0f / sqrtf(number)`.
  - `game/class.cpp`: `Class::operator new` / `delete` выровнены до 16 байт для SSE на x86_64 + проверка `if (!ptr) return;`.
- Важный плюс для 64-bit: Morpheus VM (`program.h` / `interpreter.cpp`) и `Archiver` (`archive.h`) не хранят сырые указатели на диске/в стеке — работают через целочисленные индексы `entnum + 1` и fixup-таблицы `Container<Class*>`.

### Карта всех `140` уникальных SP `gi.*` вызовов из `fgame`
1. **Core / Cvars / Cmds / Alloc (~19):** `Printf`, `DPrintf`, `WPrintf`, `WDPrintf`, `DebugPrintf`, `Error`, `cvar`, `cvar_get`, `cvar_set`, `Cvar_VariableIntegerValue`, `AddCommand`, `argc`, `argv`, `args`, `SendConsoleCommand`, `Milliseconds`, `Malloc`, `Free`, `CalcCRC`. → напрямую в `src/core/`.
2. **VFS / Localization (~12):** `FS_ReadFile`, `FS_FreeFile`, `FS_Exists`, `FS_FOpenFileWrite`, `FS_FCloseFile`, `FS_Write`, `FS_WriteFile`, `FS_FSeek`, `FS_FTell`, `FS_Flush`, `LocalizeFilePath`, `GetArchiveFileName`. → напрямую в `FS_*`.
3. **World / Collision / PVS (~15):** `LocateGameData`, `linkentity`, `unlinkentity`, `trace`, `fulltrace`, `ClipToEntity`, `pointcontents`, `pointbrushnum`, `AreaEntities`, `BoxEdicts`, `inPVS`, `AreasConnected`, `AdjustAreaPortalState`, `setmodel`, `setviewmodel`. → напрямую в `cm_dfw` / `src/server/`.
4. **Configstrings / World FX / Missions / Tricorder (~28):** `setConfigstring`, `getConfigstring`, `SendServerCommand`, `GetNumFreeReliableServerCommands`, `centerprintf`, `locationprintf`, `isClientActive`, `getUserinfo`, `setUserinfo`, `*index` (6), `SetLightStyle`, `SetDynamicLight*`, `SetFarPlane`, `SetSkyPortal`, `SetTimeScale`, `SetWeatherInfo`, `SetWind*`, `GetLightingGroup`, `GetLevelDefs`, `areSublevels`, `ProcessLoadingScreen`, `SR_LoadLevelStrings`, `MI_GetIndexFromName`, `MObjective_*` (9), `GetViewMode*` (5).
5. **Audio (3):** `Sound`, `StopSound`, `SoundLength` → OpenAL (`src/audio/`).
6. **Модели / Анимации / Морфы / Алиасы (~45):** `IsModel`, `NameForNum`, `NumAnims/Surfaces/Tags/Morphs`, `InitCommands`, `CalculateBounds`, `TIKI_CacheAnim`, `Anim_*` (9), `Frame_*` (4), `Surface_*` (2), `Morph_*` (2), `GetExpression`, `GetNextMorphTarget`, `Tag_*` (4), `Bone_GetParentNum`, `Alias_*` (8), `GlobalAlias_*` (2) → нативный **`src/asset/dfo_model_def.h/.cpp`** поверх `.dfo 2.0` + `.dfscript`.
7. **Dev-only no-op (3):** `TikiLoadFromTS`, `ToolServerGetData`, `failedcondition`.

### План следующих шагов (точка старта дома)
- **M3.2:**
  1. Расширить экспорт `.dfscript` в `tools/migrate/ef2_model.cpp`: добавить `init_server` / `init_client` команды, `anim` метаданные (`weight`, `blendtime`, `flags`, `server`/`client` frame commands), per-frame `bounds`/`delta` (в `DF3C` клипа), и глобальные/локальные `aliascache`.
  2. Написать нативный реестр моделей `src/asset/dfo_model_def.h/.cpp` (читает `.dfo 2.0` + `.dfscript`, вычисляет `Tag_Orientation` через `dfo_anim::EvalPose`, отдаёт команды, морфы, выражения, алиасы).
- **M3.3:**
  1. Адаптировать `src/engine/api/` и `src/server/` напрямую под `ef2_fgame`, убрать старый JA-геймкод (`src/game/common/`, saber/force/ICARUS-хвосты).
  2. Подключить `cm_dfw` + `.dfnav` (замена `PathFinder` в `navigate.cpp` на Recast/Detour) + `dfo_model_def`.
  3. Добиться живого прогона `m1l1a-borg_sphere` с работающими Morpheus `.scr` скриптами, Боргами, дверями, триггерами и спавном игрока.
- **M4:** Восстановить/реализовать `cgame` EF2 + `dffx` + RmlUi 1-к-1 HUD/трикодер → полностью проходимая 1-я миссия *Borg Sphere*.
