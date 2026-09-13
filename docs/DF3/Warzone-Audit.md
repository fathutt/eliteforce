# Аудит OpenWarzone/Warzone: что оттуда можно взять

**31 августа 2026, по заявке пользователя.** Репозиторий склонирован в песочницу
(`--depth 1`, разреженная выкладка `codemp/rd-warzone`, `codemp/rd-common`,
`codemp/Recast`, `codemp/navlib`) и разобран замерами, а не чтением README.

**Короткий вывод: лицензия в порядке, а код — нет, и по двум независимым
причинам.** Брать оттуда стоит идеи и один короткий список чистых сторонних
библиотек, причём библиотеки — из их собственных апстримов, а не из Warzone. Ни
одной строки рендерера.

## Состояние репозитория

| | |
|---|---|
| последний коммит | **13 февраля 2024**, «Added upscaler ignores for some textures…» |
| файлов | 3777 |
| основа | Jedi Academy MP (`codemp/`), рендерер — потомок rend2, то есть opengl2 из ioquake3 |
| заявка README | «A modern Star Wars: Jedi Knight game and engine modification for open worlds, not hallways» |

Распределение по каталогам:

| | файлов |
|---|---:|
| `lib/glsl-optimizer` | 1298 |
| `codemp/rd-warzone` | 1106 |
| `tools/wzModelConverter` | 193 |
| `tools/ModView` | 174 |
| `tools/WzBaker` | 154 |
| `codemp/game` | 137 |
| `codemp/Recast` | 78 |
| `codemp/navlib` | 20 |

## 1. Лицензия: формально совместима, фактически непроверяема

`LICENSE.txt` — обычный текст GPL v2 без каких-либо дополнений.

Заголовки файлов `codemp/rd-warzone`, посчитано скриптом по 838 файлам `.c/.cpp/.h`:

| | файлов |
|---|---:|
| GPL v2 **или новее** (исходный заголовок Quake III Arena) | 36 |
| GPL v2 **только** | 1 |
| другой заголовок (в основном тот же id/Raven) | 665 |
| **без уведомления вообще** | **136** |

**«Или новее» для нас безопасно.** GPLv2-or-later втекает в GPLv2-only: мы просто
пользуемся опцией и берём под v2. Обратное направление закрыто, но нам оно и не
нужно.

**А вот 136 файлов без заголовка — это и есть проблема**, потому что это ровно те
файлы, ради которых стоило бы приходить:

```
tr_ocean.cpp        tr_foliage.cpp      tr_instancing.cpp
tr_WorldEffects.cpp tr_lasermanager.cpp compose_models.cpp
tr_awesomium.cpp    tr_openvr.cpp       G2_bones.cpp  G2_misc.cpp
```

Формально файл без уведомления наследует лицензию проекта. Практически —
происхождения у него нет, а именно происхождение и решает, когда файл может
оказаться чужим. Ниже видно, что это не паранойя.

## 2. Три подтверждённых заражения, посчитанные

| маркер | вхождений | где |
|---|---:|---|
| Awesomium | **559** | `tr_awesomium.cpp`, `tr_cmds.cpp`, каталог `Awesomium/` с SDK-заголовками |
| HBAO | **147** | `tr_postprocess.cpp/.h`, `tr_glsl.cpp`, `tr_backend.cpp`, `tr_init.cpp`, `tr_nuklear_gui.cpp`, `glsl/hbao_fp.glsl`, `glsl/hbaoCombine_fp.glsl` |
| ShaderToy | **18** | 14 файлов GLSL: листва, трава, тесселяция, огонь, дым, `fsrSharpen`, `menuBackground` |

**Awesomium** — проприетарный встраиваемый Chromium со своей EULA и закрытым
исходником. Это внутриигровой браузер. Нам он не нужен ни за какие деньги: у нас
RmlUi и это решение принято.

**HBAO** — наше собственное правило в `CLAUDE.md` говорит прямо: HBAO+ от NVIDIA
проприетарен, **ни одной строки**. Даже если конкретно здесь это переписано с
нуля, отличить это от переноса нечем: у файлов нет происхождения.

**ShaderToy** — и вот здесь честно написано самими авторами. `glsl2/menuBackground_fp.glsl`:

```glsl
// Borrowed most of this code from inigo quilez et al
// License Creative Commons Attribution-NonCommercial-ShareAlike 3.0 Unported License.
```

**NonCommercial** несовместим с GPL. Остальные тринадцать ссылаются на
`shadertoy.com/view/4djSRW` (хеш-функции Dave_Hoskins) и `4dS3Wd` — их статус
зависит от того, что автор написал на своей странице, а умолчание ShaderToy —
та же CC BY-NC-SA.

Заражение по каталогам GLSL:

| каталог | файлов | помечено ShaderToy |
|---|---:|---:|
| `glsl` | 101 | 3 |
| `glsl2` | 110 | 9 |
| `glsl3` | 21 | 2 |

**И это самое неприятное место находки: вся ценность рендерера — в GLSL, и
именно GLSL заражён.**

## 3. Технический блокер, и он крупнее лицензионного

`rd-warzone` — **рендерер на OpenGL**. `glext.h`, `qgl.h`, `tr_fbo.cpp`,
`glBeginQuery`, `GL_SAMPLES_PASSED`, `glMultiDrawElementsIndirect`, 232 файла
`.glsl`, компилируемых в рантайме через Unity-евский `glsl-optimizer` (1298
файлов в `lib/`).

**Мы свой OpenGL-рендерер удалили** (см. `DFX-GL-Removal-Census.md`,
`DFX-GL-Dead.md`). Копировать оттуда нечего физически: там всё имеет форму
GL-конвейера — FBO вместо рендер-пассов, glsl вместо SPIR-V, состояние вместо
пайплайнов. Переносится **алгоритм**, а алгоритм лицензией не покрыт.

Это, кстати, снимает половину лицензионного вопроса: мы всё равно не могли бы
взять код как код.

## 4. Что реально стоит взять — три уровня

### Уровень A: брать, но из апстрима, а не из Warzone

**`codemp/Recast` — Recast/Detour, Mikko Mononen, лицензия zlib.** Проверено по
заголовку `DetourNavMesh.h`: «Permission is granted to anyone to use this
software for any purpose, including commercial applications». Полностью
совместимо. Это **самая ценная вещь во всём репозитории для JKA**: настоящая
навигационная сетка вместо ретейловых `.nav`.

Брать из репозитория Мононена, не отсюда. А вот **`codemp/navlib` (3964 строки)
стоит прочитать** — это готовый пример того, как Detour прикручивается к
серверу Jedi Academy: конвертация BSP в геометрию, загрузка/сохранение,
редактирование, отладочная отрисовка. Не код — образец.

`tools/meshOptimizer` — апстрим `zeux/meshoptimizer`, MIT.

### Уровень B: идеи, которые стоят внимания; код — нет

**`tr_mapping.cpp`, 3987 строк — самое интересное, что там есть, и никто больше
этого не делал.** На загрузке карты он выводит **из самого BSP**:

* карту высот (`R_CreateHeightMapImage`, 8192²),
* карту дорог (`R_CreateRoadMapImage`, по уклону нормалей),
* карту листвы (`R_CreateFoliageMapImage`),
* трассировочную карту (`MAP_INFO_TRACEMAP_SIZE` 2048),
* и списки разрешённых материалов на подсистему: `R_SurfaceIsAllowedGrass`,
  `...Grass2/3/4`, `...GrassPatches`, `...Tessellation`, `...Foliage`.

То есть: **сделать ретейловый уровень похожим на авторский под современный
движок, не трогая уровень.** Это ровно то, ради чего существует JKX. Идея
бесплатна; реализация — GL и без заголовка.

**`tr_occlusion.cpp`, 800 строк** — окклюзионные запросы GPU через
`GL_SAMPLES_PASSED` плюс `glMultiDrawElementsIndirect`. У нас тяжёлый оклюжен —
открытый пункт. Вулкановский эквивалент — `VK_QUERY_TYPE_OCCLUSION`,
`vkCmdBeginQuery` и `vkCmdDrawIndexedIndirect`. Читать стоит не ради вызовов, а
ради **расписания**: когда выдавать запрос, сколько кадров задержки терпеть,
что делать с промахом.

| остальное | строк | наш статус |
|---|---:|---|
| `tr_WorldEffects.cpp` (погода) | 3299 | VOL-07 открыта |
| `tr_surfacesprites.cpp` | 1700 | SPR-03 сделано |
| `tr_foliage.cpp` | 1273 | GLSL заражён ShaderToy |
| `tr_instancing.cpp` | 629 | SPR-03 сделано, только для сверки |
| `tr_clouds.cpp` | 523 | — |
| `tr_lasermanager.cpp` | 387 | — |
| `tr_ocean.cpp` | 197 | у нас своя вода, лейнов на неё восемь |
| `tr_cubemaps.cpp` | 179 | у нас IBL полностью |

### Уровень C: не трогать

* всё, что связано с **Awesomium** — проприетарно, и не нужно;
* всё, что связано с **HBAO** — наше собственное правило;
* четырнадцать файлов GLSL с пометкой ShaderToy, и особенно
  `menuBackground_fp.glsl` с явной CC BY-NC-SA;
* `lib/glsl-optimizer` — только GL, у нас SPIR-V;
* `lib/{zlib,libpng,jpeg-8c,libcurl}`, `codemp/bit7z` — у нас свои копии;
* `sdk/openVR` — VR не наш проект.

## 5. Процедурная рекомендация

Если когда-нибудь оттуда берётся хоть одна строка, она идёт **с запиской о
происхождении на файл**. Основание: 136 файлов рендерера не имеют лицензионного
заголовка вообще, и три независимых заражения уже видны невооружённым глазом.
Проект, в котором честно написано «CC BY-NC-SA» в одном файле, почти наверняка
имеет то же самое незадекларированным в других.

## 6. Что стоит завести в бэклог по итогам

| id | | размер |
|---|---|---|
| NAV-01 | Recast/Detour из апстрима + свой слой поверх; `navlib` прочитать как образец | L |
| OCC-01 | окклюзионные запросы на Vulkan; расписание — по мотивам `tr_occlusion.cpp` | M |
| MAP-01 | вывод карт высот/дорог/листвы и списков материалов из BSP на загрузке | L |

Ни одна из трёх не требует ни строки чужого кода.

## Источники

* [OpenWarzone/Warzone](https://github.com/OpenWarzone/Warzone)
* [Rend2 — A Modern Renderer, JKHub](https://jkhub.org/forums/topic/7468-rend2-a-modern-renderer/)
* [OpenWarzone на GitHub](https://github.com/OpenWarzone)
