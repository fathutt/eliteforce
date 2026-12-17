---
id: "AUD-08"
title: "Добавить фаззеры своих форматов (.dfw/.dfo/.dfm/.dfl/.dfscript)"
status: completed
effort: m
tags: ["aud", "аудит"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Написать фаззеры и корпусы для собственных бинарных и текстовых форматов DF3 (.dfw, .dfo, .dfm, .dfl, .dfscript) под ASan/UBSan
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** tests/, src/asset/, src/core/dfscript.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «6. ...выносить в отдельную...»): выделено из закрытого зонтика AUD-06 вместо устаревшего шага C по ретейловым .ibi.
- 17.12: Добавлены 5 libFuzzer-совместимых харнессов (tests/fuzz/fuzz_{dfw,dfo,dfm,dfl,dfscript}.cpp), детерминированный мутирующий драйвер tests/fuzz/fuzz_driver.cpp, скрипт живого прогона clang++ -fsanitize=fuzzer,address,undefined (tests/fuzz/run_libfuzzer.sh) и минимальные валидные бинарные/текстовые корпусы в tests/fuzz/corpus/{dfw,dfo,dfm,dfl,dfscript}/. Зарегистрированы 5 ASAN-целей fuzz_*_test в tests/CMakeLists.txt (0.09 с в ctest). Живой прогон libFuzzer вскрыл отсутствие проверки Remaining() перед resize() в dfw.cpp и dfl.cpp (риск OOM/тормоза на битом файле) — добавлены проверки HasAtLeast перед всеми resize(), ускорение fuzz_dfw с 7 прогонов/18с до 23509 прогонов/11с, fuzz_dfl — 102406 прогонов/11с; все 5 форматов 0 падений и 0 ошибок ASan/UBSan/LSan.
