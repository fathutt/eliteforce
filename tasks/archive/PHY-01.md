---
id: "PHY-01"
title: "Инструмент: писать ps.origin каждый серверный кадр изнутри игры"
status: completed
effort: s
tags: ["phy", "физика"]
---

## Задача
Инструмент: писать ps.origin каждый серверный кадр изнутри игры
- **§:** 46.2
- **Источник:** решение

## Заметки
- Без него «стало лучше» не доказать
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Инструмент уже написан и живёт внутри PmoveSingle: печатает origin/velocity/msec на каждый симулированный шаг, а не на кадр. Стенд его использует — tools/verify/smoke_headless.sh:3265 `echo "g_moveTrace 1"`. ДОКАЗАТЕЛЬСТВО: games/ja/game/bg_pmove.cpp:15141 `if ( g_moveTrace && g_moveTrace->integer && pm->ps->clientNum == 0 )` / :15143 `Com_Printf( "movetrace t=%i msec=%i org=%.4f %.4f %.4f vel=..." , pm->ps->commandTime, pml.msec, pm->ps->origin[0], ...` ; games/ja/game/g_main.cpp:694 `g_moveTrace = gi.cvar ( "g_moveTrace", "0", 0 , "1 prints a line for every simulated movement step of the local player" )`
