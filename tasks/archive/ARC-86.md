---
id: "ARC-86"
title: "Свести заголовки `g_shared.h`/`g_local.h`/`cg_local.h` ja/jo (до тяжёлых пар)"
status: completed
effort: l
tags: ["arc", "архитектура"]
phase: "1 Фундамент"
completed_at: 2026-12-02
---

## Задача
Свести заголовки `g_shared.h`/`g_local.h`/`cg_local.h` ja/jo (до тяжёлых пар)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #9

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #9: серьёзность важно; зона игра; доказательство: `23-game.md` #5; связано: ARC-03, ARC-09.
- 30.11 (REG-CLEAN, влито ARC-53): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: пересадить EF_NO_TED (JO) с бита 0x00000002 (конфликт с EF_HELD_BY_RANCOR) на освободившийся после ARC-10 бит 0x01000000 (+1 версия сейва). Также выпилить мертвый RetailGClient (g_shared.h:988) и свести centity_t::nextState (ARC-53).
- 02.12: 49c6c59e — bg_public.h, g_shared.h, g_local.h, cg_local.h и hitlocs.h перенесены в src/game/common/ (-5478/+492 строк); per-game скаляры в game_defs.h и game_icarus.h; EF_NO_TED->0x01000000 (32 уникальных бита); удалены RetailGClient/GClientBase/saberInfoRetail_t; centity_t::nextState сведён на указатель (ARC-53); mTargetAdjust обнуляется через F_NULL (savefields 3->2); DF3_SAVE_FORMAT_VERSION 25->26; layering 21->20, interface 1020->1016; san+ctest 48/48, release, гейт 18/18.

## Карточка

# ARC-86: свести заголовки g_shared.h / g_local.h / cg_local.h

- **Пачка:** prep-2 (1/1), после prep-1; L
- **Слово владельца (дословно, с датой):** 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** ARC-86 (аудит #9); связано ARC-03, ARC-37, ARC-09

## Цель
Три главных заголовка игр становятся общими (`common/`), расхождения — флагами механики или данными. Без этого одной библиотеки не будет.

## Готово, когда
- [x] четыре заголовка (`bg_public.h`, `g_shared.h`, `g_local.h`, `cg_local.h` + `hitlocs.h`) в `src/game/common/`, ja/jo их не держат
- [x] сейв: `DF3_SAVE_FORMAT_VERSION` `25 -> 26` и `check_saveformat.py --update`
- [x] сборки `san` и `release` без новых warning; гейт 18/18 зелёный; коммит `49c6c59e`
- [x] строка ARC-86 закрыта в реестре с sha; «Итог» заполнен; `DF3-State.md` обновлён

## Где
`src/game/{ja,jo}/game/g_shared.h`, `g_local.h`, `src/game/{ja,jo}/cgame/cg_local.h` (дифф 343/235/270 строк); разбор — `temp/df3/audit/23-game.md` #5.

## Как проверить
Полный гейт со всеми полосами сейвов, повторов, скриптов и роликов.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.
- **ARC-37 (решение 14.09): каждое расхождение по поведению — владельцу.** Поля, которые различаются по смыслу (не по форме), — в «Вопросы» списком, работу по остальным продолжать.

### Уточнения аудита 29.11 (REG-CLEAN, влита `ARC-53`)
- **Зависимости:** строго после `ARC-10`, `ARC-85`, `DET-07`, `DET-08`.
- **Решение владельца 30.11 (коллизия `eFlags` `0x00000002`):** включить `bg_public.h`; пересадить `EF_NO_TED` (JO, конфликт с `EF_HELD_BY_RANCOR`) на освободившийся после `ARC-10` бит `0x01000000` (`+1 DF3_SAVE_FORMAT_VERSION` + `check_saveformat.py --update`).
- Первым шагом выпилить мёртвый `RetailGClient` (`ja/game/g_shared.h:988`, `ja/game/g_savegame.cpp:760-847`), который держит шаблонность `GClientBase`.
- **Влита `ARC-53`:** свести `centity_t::nextState` (`cg_local.h`); проверить безопасность `memset` в `jo/cgame/cg_main.cpp:1871-1874` для `CGhoul2Info_v`.

## Вопросы

## Итог
- Коммит: `49c6c59e` (`ARC-86: unify core game headers in src/game/common`, 123 файла, +492 / -5478 строк).
- Перенесены и сведены в `src/game/common/`: `game/bg_public.h`, `game/g_shared.h`, `game/g_local.h`, `game/hitlocs.h`, `cgame/cg_local.h`; per-game скаляры (`DF3_SP_PREFIX`, `DF3_STYLES_FROM_SABER_OFFENSE`, `MAX_SHOWPOWERS`, `MAX_DPSHOWPOWERS`) и ICARUS-прелюдия вынесены в `src/game/{ja,jo}/game/{game_defs,game_icarus}.h`.
- `EF_NO_TED` пересажен на `0x01000000` (решение владельца 30.11; все 32 бита `eFlags` уникальны — 30 игровых + 2 движковых; `check_eflags.py` обновлён под единый заголовок).
- Удалены мёртвые `RetailGClient`, `GClientBase<TSaberInfo>` и `saberInfoRetail_t`; `centity_t::nextState` переведён в JO на `const entityState_t *` (`ARC-53`, 8 мест + null guards; `CG_Init_CGents` `memset` проверен как безопасный — в `centity_t` нет STL-полей).
- `mTargetAdjust` обнуляется через `F_NULL` в обеих таблицах `savefields_LevelLocals` (`savefields_baseline.txt` 3 -> 2); `DF3_SAVE_FORMAT_VERSION` `25 -> 26`; `layering_baseline.txt` 21 -> 20; потолок `check_interface.py` 1020 -> 1016.
- Поведенческих расхождений JO/JA (`ARC-37`), требующих эскалации владельцу, не обнаружено.
- Проверки: `san` + `ctest` 48/48, `release`, гейт 18/18 (`policy`, `release`, `tests` 49/49, `smoke`, `smokejo`, `smokesave`, `smokejosave`, `smokereplay`, `smokejoreplay`, `smokesaveleak`, `smokelevelreset`, `smokejolevelreset`, `smokescripta`, `smokescriptb`, `smokejoscripta`, `smokejoscriptb`, `smokecutscene`, `smokejocutscene`).
