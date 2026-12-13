---
id: "ICA-11"
title: "Реализовать корутинную VM .dfscript и мост к Q3_Interface"
status: completed
effort: l
tags: ["ica", "скрипты"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Написать чистую корутинную VM .dfscript (src/game/common/script/: wait в int64 мкс, task/dowait, signal/wait_signal, affect insert/flush, лимиты/типы, сейв DF3_SAVE_FORMAT_VERSION +1) и мост к Q3_Interface с тестами
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/game/common/script/, src/game/common/sim/Q3_Interface.cpp, tests/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «7. бьем и расширяем»): срез 2/4 разбиения ICA-09.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): сняты ARC-13 и BEN-82 (старый ICARUS удаляется в ICA-09); покрыть юнит-тестами новой VM поведение flush/rotate и отмену дочерней task при живом родителе.
- 13.12: реализована чистая корутинная VM .dfscript (src/game/common/script/script_vm.{h,cpp}: wait в int64 мкс с переносом остатка, task/start/wait_task/start_and_wait/cancel, signal/wait_signal/on signal, affect insert/flush, flush, rotate/free, лимиты, file:line, детерминированный сейв DFSL/DFSV, DF3_SAVE_FORMAT_VERSION 29->30) и мост game_script.{h,cpp} к Q3_Interface; юнит-тест dfscript_vm_test (71/71 ASan+UBSan, мутация cancel rc=1), гейт PASS, commit f0223efc
