---
id: "ICA-10"
title: "Портировать dfscript_code из DF2 и добавить task/affect/on signal"
status: completed
effort: m
tags: ["ica", "скрипты"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Портировать dfscript_code.{h,cpp} из DF2 в DF3, расширить общую грамматику конструкциями task/affect/on signal (DF-Shared-Script.md §3), покрыть ctest и оставить записку DF2
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/core/dfscript_code.h, src/core/dfscript_code.cpp, tests/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «7. бьем и расширяем»): срез 1/4 разбиения ICA-09.
- 13.12: портирован src/core/dfscript_code.{h,cpp} из DF2 (0 движковых заголовков) и расширен грамматикой DF-Shared-Script.md §3/§8 (on signal [once], task, affect [insert|flush], контекстный loop), подключён в CMake и ctest (dfscript_code_test 58/58 ASan+UBSan, мутация rc=1); кросс-проверка 1115/1115 живых .dfscript DF2 0 ошибок, оставлена записка DF2 (temp/df2/from-df3-13-12.md), гейт 5/5 PASS, commit 962d62b7
