# ⚠ ВОССТАНОВЛЕНИЕ ЗАКОНЧЕНО. Читать перед `JKX-Pending-Index.md`, который в части путей к мбоксам неверен

**31 августа, заход `claude-f2`.** Одиннадцать документов `claude/patches/*.mbox`
были удалены из проекта в предположении, что все патчи уже в git. Предположение
было неверным: ни одна из серий не была влита. Удаление необратимо.

`JKX-Pending-Index.md` в редакции от 17:22 всё ещё перечисляет их все и говорит,
где они лежат. **Он в этой части неверен.** Не тратьте время на `project_read`
по этим путям: их нет.

---

## СОСТОЯНИЕ НА 1 СЕНТЯБРЯ, 03:25 UTC

**Единственных копий не осталось. Десять серий из одиннадцати закрыты; серия B
закрыта по существу.**

| # | серия | патчей | состояние |
|---|---|---:|---|
| A | светосетка PBR-35 | 4 | **закрыта** |
| B | margin | 9 | **закрыта по существу**: инструмент, рейтинг и обе находки — в `main`. Открыто: подключить `margin.py` к остальным восьми инструментам |
| C | console-vocab | 6 | **закрыта** |
| D | savegame | 3 | закрыта |
| E | skin parse | 3 | закрыта |
| F | strings | 6 | закрыта |
| G | cluster tests | 3 | **закрыта** |
| H | readers `.wav`/`.roq`/`.rof` | 3 | закрыта |
| I | ambient sets | 4 | **частично**: слой грамматики за синком и его тест — нет |
| J | склейка `ext_data` | 5 | закрыта |
| K | границы `.dat` | 6 | **закрыта, применена заново из мбокса** |

### Что ушло на `main`

| порция | вершина | коммитов | сбор |
|---|---|---:|---|
| 1 | `9d4e0ce` → `11eee6e` | 20 | зелёный, 2612 с |
| 2 | `11eee6e` → `dcc0a04` | 5 | зелёный, 2616 с |
| 3 | `dcc0a04` → `b7db710` | 7 | зелёный, 2386 с |
| 4 | `b7db710` → *(отклонён)* | 3 | **красный**, не пушен |
| 4b | `b7db710` → `9c7fb5f` | 5 | зелёный, 2357 с |
| 5 | `9c7fb5f` → `517a9b9` | 3 | зелёный, 2349 с |

**40 коммитов, шесть сборов, пять пушей.** Красный сбор не пушен; его причина
разобрана замером и поправлена — см.
[JKX-Session-31-08-2100.md](JKX-Session-31-08-2100.md).

### Две крупнейшие находки захода

**Камера стояла на одну единицу мира вбок.**
`projectionMatrix[12] = 2 * zProj / width` в `R_SetupProjection` — строка
Quake3e со стереоразносом, зашитым в единицу, и без парной поправки в `[8]`.
Сокращается в `1 / tan(fovX/2)`. Кадр этому геометрически согласован (потому
никто и не видел), а сетка кластеров — нет. Найдено тестом серии G, который
компилирует и гоняет настоящий `cluster.glsl`.

**Проверка анимации проходила, когда модель исчезала.** Найдено переписью
запасов серии B на первом же зелёном прогоне: запас 40 при планке «не меньше
1600 различий по всему кадру». Комната **без модели вовсе** давала 33306 и
проходила. Обе мутации прогнаны на этом дереве:

| мутация | результат |
|---|---|
| модель убрана перед кадром b | `none:b` = 0, отчёт единственный; **`b:a` = 33306 и по-прежнему проходит** — дыра воспроизведена по требованию, прогон красный |
| первый кадр снят дважды | `b:a` = 0, отчёт единственный; обе претензии присутствия стоят |

И арифметика зелёного прогона: `33306 + 33306 = 66612`, ровно.

**Лейн тональной кривой не возвращал кривую.** `set r_toneMap 0` при умолчании 2:
все общие проверки после блока мерили кадр без кривой и обращали его через ACES.
Починено `reset` плюс контрольным кадром. Померено двумя независимыми числами:
`jkx_tone_restored` идентичен `jkx_inmap` при пороге 1, и `jkx_seam1` на этом
лейне теперь читает 211..230 — как на шести здоровых, где читал 196..248.

### Что осталось

1. **Серия B, хвост** — подключить `margin.py` к остальным восьми инструментам
   (`tga_box_spread` 15 мест, `tga_box_delta` 13, `tga_grey_levels` 7,
   `tga_dominant` 4, `tga_roughness` 3, `tga_atlas_coverage` 3, `tga_max_step` 2,
   `tga_soft_edge` 2). Подключены `tga_diff_where` и `tga_mean_delta`.
   Не подключаются намеренно: `tga_fade_sequence`, `tga_colour_change`,
   `tga_distinct`.
2. **Прогнать перепись на полном сборе:** `python3 tools/ci/margins.py sweep.log --top 40`.
   Тринадцать лейнов из ста — это тринадцать лейнов из ста.
3. **Померить мутацию `jkx_ao_turned`** — вес среза в `ao.frag`
   (`float weight = 1.0 / slice_len2;`). Единственная строка тесного конца, про
   которую нельзя сказать, есть ли у неё запас.
4. **Остаток серии I** — грамматика наборов эмбиента за синком из пяти
   указателей и `tests/amb_sets_test.cpp`. Стенд её не достаёт: фикстура
   нарочно без `sound/sound.txt`.

---

## Исходная запись, 31 августа 20:30 UTC

### Девятнадцать коммитов поверх `9d4e0ce`

```
964c367 the fonts are called what they are, and the .sp reader gets a test at last
9156c30 the reader libpng called had no end, and its allocation was 32 bits wide
188c45e a handler that must not return, returning, and any .jpg in any pk3 behind it
61f5d99 the saved game's chunk header is somebody else's, and nobody looked at it
e91461c arithmetic over other people's bytes, with no bound of its own
543174e the ambient set reader gave two answers for one file, and neither was bounded
bd36317 two debug blocks were not switched off, they were uncompilable, and nothing said
aa9572e thirteen scanf fields as long as whatever the input says, and a gate for them
0380737 a trim that could empty the string and carried on indexing it
b1ddee5 half the renderer's unbounded string calls, and the two that were live
698f451 two holes in the string gate, and it was counting comments as code
da21288 "chop the extension" wrote off both ends of the buffer, in four places
1d084fd the grid says what the overbright shift cost it, and the counters stop leaking
ada47a2 a green series is delivered in the session it went green, not the next one
35166ff four numbers out of a motion file, none of them compared with its length
84ea9b5 the .roq player said how big its own buffers should be, and nobody asked
2e84c7d the .wav reader had no boundary, and its sample count was a promise
eef8193 ext_data: one concatenation for six loaders, recovered from a patch I deleted
1bcbba9 the back end, split, and the regression it found - mine, from this morning
```

### Новые файлы первой двадцатки

```
code/qcommon/jkx_wav_parse.h          tests/wav_parse_test.cpp
code/qcommon/jkx_roq_check.h          tests/roq_check_test.cpp
code/qcommon/jkx_roff_check.h         tests/roff_check_test.cpp
code/qcommon/jkx_strip_ext.h          tests/strip_ext_test.cpp
code/qcommon/jkx_inside_quotes.h      tests/inside_quotes_test.cpp
code/qcommon/jkx_amb_parse.h          tests/amb_parse_test.cpp
code/qcommon/jkx_saved_game_chunk.h   tests/saved_game_chunk_test.cpp
code/qcommon/jkx_sp_parse.h           tests/sp_parse_test.cpp
code/rd-vulkan/tr_skin_parse.h        tests/skin_parse_test.cpp
code/rd-vulkan/tr_image_jpg_error.h   tests/jpeg_handler_test.cpp
code/rd-vulkan/tr_image_png_bounds.h  tests/png_bounds_test.cpp
tools/ci/check_g2timing.py
tools/ci/scanf-width-baseline.txt  strings-renderer-baseline.txt  strlen-math-baseline.txt
```

Одиннадцать тестов, все зарегистрированы и в `local.sh`, и в `ci.yml`.
Суммарно **1 468 000 с лишним проверок** и **117 мутаций**, из которых
**113 красные**.

### Новые файлы серий C, K и B

```
tools/ci/check_console_vocab.py    tools/ci/check_shots.py
tools/ci/shots-baseline.txt
tools/ci/check_dat_bounds.py       tools/ci/check_bound_offset.py
tools/verify/margin.py             tools/ci/margins.py
```

## Правило, которым это оплачено

**Зелёная серия уходит на `main` в том же заходе, в котором стала зелёной.**
Не «закоммитить», а «доставить»: бандл в `Downloads\jkx\`, свип на машине
пользователя, push. Записано в `CLAUDE.md`.

**За этот заход правило соблюдено шесть раз подряд**, включая один случай, когда
сбор оказался красным: порция не была запушена, причина разобрана замером,
поправлена и пересобрана целиком.
