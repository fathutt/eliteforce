---
id: "DET-09"
title: "Фиксированный шаг Pmove по умолчанию в обеих играх (решено владельцем 26.10)"
status: completed
effort: l
tags: ["det", "геймплей"]
phase: "1 Фундамент"
completed_at: 2026-12-02
---

## Задача
Фиксированный шаг Pmove по умолчанию в обеих играх (решено владельцем 26.10); замер прыжка/бега до и после
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #8

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #8: серьёзность важно; зона игра; доказательство: `bg_pmove.cpp:15107-15151`, `g_main.cpp:701` [П]; связано: ARC-37, CAM-02.
- СЛОВО ВЛАДЕЛЬЦА 26.10 (развилка 1, фиксированный шаг Pmove): «делаем».
- 30.11 (REG-CLEAN, A2611-26): обязательно пробросить pmove_fixed/pmove_msec в ja/cgame/cg_predict.cpp:680-768 (иначе рассинхрон предсказания!), портировать в JO, починить 3 часов saberBlockingTime и Q_irand(pml.frametime,100).
- 02.12: 188e0054 — pmove_fixed=1 / pmove_msec=8 по умолчанию в JA и JO; G_ConfigurePmoveFixed проброшен в g_active.cpp и cg_predict.cpp обеих игр; портированы fixed-step Pmove и g_moveTrace в JO; saberBlockingTime сведён на pm->cmd.serverTime (4 места); Q_irand(pml.frametime,100) заменены на pml.frametime*15.0f; замер ft=8/16/32/80 мс: разброс прыжка 18.02u->0.002u в JA и JO; MOVE_HI<=8 в smoke_headless.sh (красный ДО, зелёный ПОСЛЕ); san+ctest 48/48, release, гейт 12/12.

## Итог
- Коммит: `188e0054` (`DET-09: enable fixed-step Pmove (8 ms) by default in JA and JO`).
- `pmove_fixed = "1"`, `pmove_msec = "8"` по умолчанию в JA и JO; общий хелпер `G_ConfigurePmoveFixed()` в `src/game/common/game/g_local.h` проброшен в серверный `g_active.cpp` и клиентское предсказание `cg_predict.cpp` обеих игр; fixed-step `Pmove` и `g_moveTrace` портированы в JO.
- Починены 3 часов `saberBlockingTime` (4 сравнения с `cg.time` в `ja/game/{bg_pmove,bg_panimate}.cpp` переведены на `pm->cmd.serverTime`) и 3 вызова `Q_irand(pml.frametime, 100) >= 50` (переведены на `Q_flrand(0.0f, 1.0f) < pml.frametime * 15.0f`).
- Замеры (`--null-gpu`, `fixedtime` 8 / 16 / 32 / 80 мс): разброс высоты прыжка упал с `18.02 u` до `0.002 u` в обеих играх; падение JA (240 u) — разброс скорости удара `46.40 u/s -> 4.00 u/s`; падение JO (140 u) — `8.00 u/s -> 2.40 u/s`.
- В `DF3_SMOKE_MOVE` добавлена проверка `MOVE_HI <= 8` (увидена красной на старом бинаре `34 ms > 8 ms`, зелёной на новом `1-8 ms` в JA и JO).
- Проверки: `san` + `ctest` 48/48, `release`, гейт 12/12 (`policy`, `release`, `tests` 49/49, `smoke`, `smokejo`, `move`, `smokereplay`, `smokejoreplay`, `smokesave`, `smokejosave`, `smokelevelreset`, `smokejolevelreset`).
