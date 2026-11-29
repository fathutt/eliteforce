---
id: "LDR-06"
title: "Q_atof вместо оставшихся ~117 atof"
status: in-progress
effort: m
tags: ["ldr", "загрузчики", "partial"]
phase: "1 Фундамент"
---

## Задача
Q_atof вместо оставшихся ~117 atof: src/game/{ja,jo}/game/Q3_Interface.cpp, src/game/ja/cgame/cg_view.cpp, src/core/cvar.cpp и др.; tr_shader.cpp сделан
- **§:** 45.5
- **Источник:** находка 16
- **Пачка/находка:** Quake3e · находка 16 · взять
- **Источник кода:** КАНДИДАТ: fast_float — тройная лицензия Apache/MIT/BSL, брать по MIT. Подтвердить перед взятием
- **Эпик: разбор:** чтение чисел

## Заметки
- 1e999 кладёт не-конечное в wave->amplitude; проверки против NaN молча ложны
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Q_atof написан и весь путь материалов (75 вызовов в tr_shader.cpp) переведён — та часть заметки про wave->amplitude закрыта. Всего голых atof осталось ~117 из 212, почти все в коде игр (games/ja, games/jo) и в code/qcommon/cvar.cpp. ДОКАЗАТЕЛЬСТВО: shared/qcommon/q_string.cpp:458 `float Q_atof( const char *str )` с отсечкой не-конечных: `if ( !( f > -3.402823466e+38f && f < 3.402823466e+38f ) ) { return 0.0f; }`; code/rd-vulkan/tr_shader.cpp:470 `width = Q_atof(token);` — в tr_shader.cpp 75 вызовов Q_atof и ноль голых atof. Остаток: games/ja/game/Q3_Interface.cpp:660 `val = atof( numString );` (26 вызовов в файле), games/jo/game/Q3_Interface.cpp — 24, games/ja/cgame/cg_view.cpp — 12 и т.д.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Числа в заголовке устарели: путь материалов (75 вызовов в tr_shader.cpp) переведён на Q_atof, осталось ~117 голых atof в коде игр и cvar.cpp. ПРАВКА: «Q_atof вместо оставшихся ~117 atof: src/game/{ja,jo}/game/Q3_Interface.cpp, src/game/ja/cgame/cg_view.cpp, src/core/cvar.cpp и др.; tr_shader.cpp сделан».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Q_atof вместо atof (212 вызовов, 75 в tr_shader.cpp)»
