---
id: "FND-55"
title: "Починить 4 бага q_shared.cpp: COM_ParseString/Ext/Init и unsigned индекс va()"
status: completed
effort: s
tags: ["fnd", "ядро"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пачка фиксов src/core/q_shared.cpp + common.cpp + ctest: (1) FND-55 — исправить (*s)[0]==0 в COM_ParseString, удалить мёртвую CG_Asset_Parse и сверить с ретейлом .sab/.wpn/.npc/.itm; (2) FND-54 — не уходить за NUL на незакрытой кавычке в COM_ParseExt; (3) FND-56 — звать COM_ParseInit() в Com_CatchError и Com_Init; (4) FND-67 — unsigned int в va()
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/q_shared.cpp; src/core/common.cpp; src/game/common/cgame/cg_main.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-06; рабочий ключ C06). Тяжесть: мёртвая проверка. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по q_shared.cpp — влиты FND-54, FND-56, FND-67.
- 17.12: починены COM_ParseString ((*s)[0]), COM_ParseExt (незакрытая кавычка ставит *data_p=NULL без чтения за NUL), COM_ParseInit в Com_Init/Com_CatchError, unsigned index в va(), удалён мёртвый CG_Asset_Parse; добавлен q_shared_parse_test RED->GREEN.
