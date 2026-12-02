---
id: "ARC-85"
title: "`Game_ResetLevelState()` со списком глобалов + полоса"
status: completed
effort: l
tags: ["arc", "архитектура"]
phase: "1 Фундамент"
completed_at: 2026-12-02
---

## Задача
`Game_ResetLevelState()` со списком глобалов + полоса «две карты подряд в одном процессе под ASan» + проверка, что `dlclose` выгружает
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #5

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #5: серьёзность важно; зона игра; доказательство: `sv_game.cpp:401-415`, `g_main.cpp:858-985`, `23-game.md` #3; связано: ARC-03, FND-104.
- 30.11 (REG-CLEAN, влито FIX-65 и FND-104): СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да». Решено: Game_ResetLevelState() — главный механизм сброса без перезагрузки .so (без костыля -fno-gnu-unique). Учесть STB_GNU_UNIQUE на Linux, ~1017 file-scope глобалов и 18 function-local static (exitViewDebounce в g_svcmds.cpp:157 и др.), numVehicles/numVehicleWeapons.
- 02.12: проведён полный разбор мутабельных символов jagamex86_64.so (815) и jogamex86_64.so (690) и факт STB_GNU_UNIQUE (dlclose на Linux не выгружает jagamex86_64.so); реализованы Game_ResetCommonLevelState()/Game_ResetLevelState()/CG_ResetLevelState() (включая FND-104 numVehicles/numVehicleWeapons/g_vehicleInfo, g_roff, modelsAlreadyDone, dummyGhoul2, NAV pools, ICARUS uniqueID, все function-local static включая exitViewDebounce) + sv_keepGameDll=1; добавлены --null-gpu полосы smokelevelreset/smokejolevelreset (и ASan-шаг в ci.yml), видены красными на FND-104 (ASan UAF) и мутации exitViewDebounce, зелёные под san+release (1s), гейт 12/12, commit 4c7b269d.

## Карточка

# ARC-85: сброс состояния игры без опоры на выгрузку библиотеки

- **Пачка:** prep-1 «подготовка слияния» (1/3…3/3): ARC-85, DET-07, DET-08 — до тяжёлых пар ARC-03
- **Слово владельца (дословно, с датой):** 26.10 по аудиту OPS-05: «заводим строки»; порядок пачек — «пиши» (26.10, на предложение: молчаливые отказы → FND-70 → saves-1 → подготовка слияния).
- **Строки реестра:** ARC-85 (аудит #5); связано ARC-03, FND-104

## Цель
Явный `Game_ResetLevelState()` (по библиотеке игры), вызываемый из `InitGame`, со списком мутабельных глобалов и статиков, которые сейчас обнуляет только `dlclose`; полоса «две карты подряд в одном процессе под ASan» (и вариант без выгрузки библиотеки); проверка, что `dlclose` действительно выгружает. Это условие одной библиотеки на обе игры.

## Готово, когда
- [ ] список глобалов (опись: ja 399+72, jo 275+63, common 59+17) разобран: сброшено / константа / сознательно живёт
- [ ] новая полоса зелёная и была красной на мутации (убран один сброс)
- [ ] сборки `san` и `release` без новых warning; гейт по задаче (AGENTS.md «Проверки»); коммит `ARC-85: <суть>`
- [ ] строка ARC-85 закрыта в реестре с sha (df3-registry); «Итог» ниже; DF3-State.md

## Где
`src/server/sv_game.cpp:401-415`, `src/game/ja/game/g_main.cpp:858-985`, jo `g_main.cpp`; разбор — `temp/df3/audit/23-game.md` #3, метрики `00-map-metrics.md` §3.

## Как проверить
Полоса: map A → map B → map A в одном процессе, без выгрузки модуля; сравнение состояния/отпечатка мира с прогоном «с выгрузкой». Плюс `smokesave smokejosave smokereplay smokejoreplay`.

## Не трогать / спросить владельца
- Поведение игры не меняется, кроме того, что описано в «Цели»; любое наблюдаемое изменение сверх неё — вопрос владельцу.
- Один механизм платформы для обеих игр (библия 13.10, слово владельца 22.10); правка в `ja/` и `jo/` — только пока файлы не сведены (ARC-03), одинаково в обоих.
- Номера строк — по аудиту на 8afca4db; сверить с деревом.
- Поведение на честном прохождении не меняется; если найдутся глобалы, которые ретейл НЕ сбрасывал между картами и это видно игроку, — вопрос владельцу.

### Уточнения аудита 29.11 (REG-CLEAN, влиты `FIX-65` и `FND-104`)
- **Решение владельца 30.11:** `Game_ResetLevelState()` — главный механизм сброса без перезагрузки `.so` (без `-fno-gnu-unique`); учесть `STB_GNU_UNIQUE` на Linux.
- Свежий замер: **~1017 file-scope + 18 function-local `static`** (критично: `exitViewDebounce` в `common/game/g_svcmds.cpp:157`, `said`/`said2` в `ja/cgame/cg_players.cpp:7273,7662`, `tempLock`/`sentTime`, `zoomSoundTime`, `speechDebounceTime`, `numVehicles`/`numVehicleWeapons` из `FND-104`, `delayedShutDown`, `killPlayerTimer`, `player_locked`, `in_camera`, `g_bCollidableRoffs`).
- Полосу двух карт подряд под ASan делать под `--null-gpu` (`BEN-112`).

## Вопросы

## Итог
02.12 (`4c7b269d`): разобраны 815 (JA) и 690 (JO) мутабельных символов `.so`; на Linux подтверждено `RTLD_NOLOAD != NULL` после `dlclose(jagamex86_64.so)` (`STB_GNU_UNIQUE`); реализованы `Game_ResetCommonLevelState()`/`Game_ResetLevelState()`/`CG_ResetLevelState()` (включая `FND-104`, `g_roff`, `modelsAlreadyDone`, `dummyGhoul2`, NAV-пулы, ICARUS `uniqueID`, все function-local static включая `exitViewDebounce`) и `sv_keepGameDll=1`; полосы `smokelevelreset`/`smokejolevelreset` видены красными на `FND-104` (ASan UAF) и мутации `exitViewDebounce`, зелёные на `san` и `release` (1s).
