---
id: "ARC-44"
title: "Две РАЗНЫЕ системы навигации"
status: cancelled
effort: xl
tags: ["arc", "архитектура"]
---

## Задача
Две РАЗНЫЕ системы навигации: у Изгоя class CNavigator, у Академии namespace NAV
- **Источник:** находка 14.09
- **Файл:** games/{ja,jo}/game/g_nav.h

## Заметки
- ЗАМЕР 14.09. WAYPOINT_NONE у Изгоя -1, у Академии 0 — и это не опечатка, а подпись двух разных подсистем. У Изгоя class CNavigator и старое API: navigator.GetNearestNode, NAV_CalculatePaths, NAV_CalculateSquadPaths, NAV_TestBestNode, NPC_GetMoveDirection, NAV_CheckAhead — всё это объявлено в g_nav.h и у Академии отсутствует вовсе. У Академии namespace NAV с typedef int TNodeHandle, где НОЛЬ и означает "нет узла": NAV::EstimateCostToGoal, NAV::GetNearestNode, NAV::TestEdge; плюс три отладочных флага (NAVDEBUG_showGrid, showNearest, showPointLines), которых нет у Изгоя. СЛЕДСТВИЕ: g_nav.h несводим, пока не сведены сами навигаторы. Это работа размером с ARC-06, а не строка ARC-03. Затрагивает g_nav.cpp, g_navnew.cpp, g_navigator.cpp/h, NPC_move.cpp, NPC_behavior.cpp, NPC_combat.cpp, AI_Utils.cpp, AI_Stormtrooper.cpp. ПОКА НЕ РЕШЕНА — g_nav.h в списке пропускаемых наравне с wp_melee.cpp.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «устарела», уверенность высокая. ОСНОВАНИЕ: Поглощена NAV-01: DF3-NAV-01-Recast.md §2 — «замок ARC-44 снимается не сведением, а тем, что сводить становится нечего»; Where-We-Are 15.09 — «сводить навигацию значит делать работу, которую потом удалят». ПРАВКА: снято: поглощено NAV-01; g_nav.h и навигационные пары остаются поигровыми до NAV-01.
