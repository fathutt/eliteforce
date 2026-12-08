---
id: "ICA-11"
title: "Реализовать корутинную VM .dfscript и мост к Q3_Interface"
status: pending
effort: l
tags: ["ica", "скрипты"]
phase: "m01-slice-d2"
dependencies: ["ICA-10"]
---

## Задача
Написать чистую корутинную VM .dfscript (src/game/common/script/: wait в int64 мкс, task/dowait, signal/wait_signal, affect insert/flush, лимиты/типы, сейв DF3_SAVE_FORMAT_VERSION +1) и мост к Q3_Interface с тестами
- **Блокер:** ICA-10
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/game/common/script/, src/game/common/sim/Q3_Interface.cpp, tests/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «7. бьем и расширяем»): срез 2/4 разбиения ICA-09.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сняты ARC-13 и BEN-82 (старый ICARUS удаляется в ICA-09); покрыть юнит-тестами новой VM поведение flush/rotate и отмену дочерней task при живом родителе.
