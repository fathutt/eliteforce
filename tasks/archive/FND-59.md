---
id: "FND-59"
title: "Починить 4 бага core (Cbuf_Execute, Info_Print, Q_isanumber/Cvar_Validate, Q_strcat)"
status: completed
effort: s
tags: ["fnd", "ядро"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пачка фиксов ядра + ctest: (1) FND-59 — при обрезке длинной строки в Cbuf_Execute пропускать хвост до разделителя; (2) FND-60 — буферы MAX_INFO_KEY/VALUE (1024) и границы в Info_Print; (3) FND-63 — errno=0 и std::isfinite в Q_isanumber + границы float->int в Q_isintegral/Cvar_Validate; (4) FND-68 — удалить мёртвый Com_BeginRedirect и громко предупреждать при переполнении Q_strcat
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/core/cmd.cpp; src/core/common.cpp; src/core/q_string.cpp; src/core/cvar.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\core.md C-10; рабочий ключ C10). Тяжесть: неверное поведение. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): укрупнена пачка по core-misc — влиты FND-60, FND-63, FND-68.
- 17.12: Cbuf_Execute сбрасывает весь хвост переполненной строки с предупреждением, Info_Print ограничен MAX_INFO_KEY/VALUE, Q_isanumber/Q_isintegral/Cvar_Validate чистят errno/NaN/UB, удалён мёртвый Com_BeginRedirect, Q_strcat громко предупреждает при переполнении; покрыто qstring_test.
