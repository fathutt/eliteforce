---
id: "FIX-07"
title: "r_nocull: у нас ==1, у Quake3e любое ненулевое"
status: completed
effort: s
tags: ["fix", "графика"]
---

## Задача
r_nocull: у нас ==1, у Quake3e любое ненулевое
- **§:** 5
- **Источник:** находки 8,14
- **Пачка/находка:** Quake3e · находка 8 · СНАЧАЛА РАЗОБРАТЬСЯ | Quake3e · находка 14 · разобраться

## Заметки
- Сначала выяснить, чем в JK занято r_nocull 2
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_main.cpp:70 — "if (r_nocull->integer == 1) {"; тот же ==1 на tr_main.cpp:140; code/rd-vulkan/tr_world.cpp:1257/1259 — "if ( r_nocull->integer!=1 && !tr_drawingAutoMap )" / "if (r_nocull->integer!=1)". Описание cvar'а на tr_init.cpp:1343 про значение 2 ничего не говорит.
- СДЕЛАНО 13.09, коммит 48309dc: флаг сравнивался с единицей в четырёх местах, а cvar принимает любое ненулевое; приведено к «!= 0», как у Quake3e, и справка cvar-а переписана.
