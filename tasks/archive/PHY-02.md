---
id: "PHY-02"
title: "Фиксированный шаг pmove с переносом остатка"
status: completed
effort: m
tags: ["phy", "физика"]
---

## Задача
Фиксированный шаг pmove с переносом остатка
- **§:** 46.2
- **Блокер:** PHY-01
- **Источник:** решение

## Заметки
- Апекс прыжка 44-49 против 53-55 — расхождение измерено
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Фиксированный шаг реализован в games/ja (остаток дорабатывается укороченным последним шагом, есть кламп 200 мс), выключен по умолчанию. Числа в заметке устарели: в дереве измеряется падение и скорость удара (-615.2 против -574.4, smoke_headless.sh:3242-3246), а не апекс 44-49/53-55. В games/jo pmove_fixed/pmove_msec отсутствуют вовсе. ДОКАЗАТЕЛЬСТВО: games/ja/game/bg_pmove.cpp:15199 `if ( !pmove->pmove_fixed ) { PmoveSingle( pmove ); return; }` / :15233-15241 `int msec = finalTime - pmove->ps->commandTime; if ( msec > pmove->pmove_msec ) msec = pmove->pmove_msec; pmove->cmd.serverTime = pmove->ps->commandTime + msec; PmoveSingle( pmove );` ; games/ja/game/g_main.cpp:701 `pmove_fixed = gi.cvar ( "pmove_fixed", "0", CVAR_ARCHIVE , ...)`
