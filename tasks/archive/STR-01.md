---
id: "STR-01"
title: "Ратчет check_strings.py: оставшиеся strncpy/strncat"
status: completed
effort: xs
tags: ["str", "гейты"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Ратчет check_strings.py: оставшиеся strncpy/strncat (37 в 12 файлах на 27.08 — перемерить) заменить на ограниченные (Q_strncpyz); на нуле перевести в BANNED
- **§:** 39
- **Источник:** ратчет
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: fmt (MIT) — типобезопасное форматирование, есть безопасный printf с позиционными аргументами. 110 вызовов закрываются заменой, а не разбором по месту
- **Эпик: разбор:** переполнения строк

## Заметки
- Счётчик может только уменьшаться
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. sprintf разобран целиком (61 вызов) и переведён из ратчета в запрет; strncpy/strncat осталось 37 вызовов в 12 файлах вместо 110. Ратчет ("счётчик может только уменьшаться") существует и стоит в CI (.github/workflows/ci.yml:63), но остаток работы ещё есть. ДОКАЗАТЕЛЬСТВО: tools/ci/check_strings.py:44 `BANNED = ("strcpy", "strcat", "vsprintf", "sprintf")`, :13 "sprintf moved into that group when the last of its sixty-one call sites went"; запуск tools/ci/check_strings.py: "no unbounded string calls; 37 ratcheted call(s) in 12 file(s)".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: sprintf разобран целиком и запрещён (check_strings.py:44); «110 вызовов» устарело — на 27.08 осталось 37 strncpy/strncat в 12 файлах. Размер и цель изменились. ПРАВКА: Новая формулировка: «Ратчет check_strings.py: оставшиеся strncpy/strncat (37 в 12 файлах на 27.08 — перемерить) заменить на ограниченные (Q_strncpyz); на нуле перевести в BANNED». Разм. S.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Разбор sprintf/strncpy/strncat по месту (110 вызовов)»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сжато до XS — осталось всего 20 вызовов strncpy в 10 файлах (0 strncat); перенести в BANNED и удалить strings_baseline.txt.
- 17.12: Replaced remaining 15 strncpy sites (+2 renderer strcpy sites) with bounded copy/memcpy, moved strncpy/strncat into BANNED in check_strings.py, deleted strings_baseline.txt.
