---
id: "MTH-02"
title: "Заменить 11 макросов Vector* (30 вызовов) на inline-функции"
status: completed
effort: xs
tags: ["mth", "типы"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Заменить 11 оставшихся макросов Vector* в src/core/q_math.h:210-287 (30 вызовов по всему src/) на inline-функции без clang-кодмода и сверки бинарников
- **§:** 40
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО 08.09, угол «инструмент, а не библиотека»: снятие макросов — тоже кодмод на clang. Оракул у задачи уже есть: сверка стрипнутых бинарников
- **Эпик: разбор:** типы
- **Файл:** src/core/q_math.h

## Заметки
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: shared/qcommon/q_math.h содержит 11 строк `#define Vector...` (VectorScale2M/VectorCopy2M/VectorClear2M/VectorScaleM/VectorCopyM/VectorClearM/VectorScaleVector/VectorInverseScaleVector/VectorScaleVectorAdd/VectorAverage/VectorNegate), например :285 `#define VectorScaleVectorAdd(c,a,b,o) ((o)[0]=(c)[0]+((a)[0]*(b)[0]),...)`. То же число макросов в базовом импорте d3b39a8; git log по shared/qcommon/q_math.h — только два коммита (импорт и сборочный), ни один макрос не снят.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Живо: 11 макросов Vector* в q_math.h, ни один не снят; согласуется с REPO-LAYOUT §4 («макрос только там, где функцией не сделать»). Оракул — сверка бинарников, не картинка.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): блокер MTH-01 снят; фактический объём — 30 вызовов = XS.
- 17.12: Replaced all 11 Vector* macros in src/core/q_math.h (and duplicate in cg_main.cpp) with type-safe inline/template functions; verified single-evaluation in qstring_test.
