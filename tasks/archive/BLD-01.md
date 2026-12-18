---
id: "BLD-01"
title: "Ни одного флага упрочнения"
status: completed
effort: s
tags: ["bld", "сборка"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Ни одного флага упрочнения: ни -fstack-protector, ни _FORTIFY_SOURCE, ни relro/now, ни -Wformat-security
- **Источник:** AUD-01, issue OpenJK #725
- **Файл:** CMakeLists.txt, tools/ci/local.sh
- **Пачка/находка:** AUD-01 07.09; JACoders/OpenJK#725
- **Эпик: разбор:** флаги упрочнения сборки

## Заметки
- JACoders/OpenJK#725 предлагает набор флагов упрочнения. ПРОВЕРЕНО У НАС: в CMakeLists.txt НЕТ НИ ОДНОГО (grep по -fstack-protector, -D_FORTIFY_SOURCE, -Wformat-security, -fPIE/-pie, -Wl,-z,relro,-z,now пуст; единственное упоминание стека — «-z stack-size=4000000» и только под ASan).
- ПОЧЕМУ ЭТО НЕ ГИГИЕНА, А ПО ДЕЛУ: по LIM-09 замерено, что R_SubdividePatchToGrid держит 474960 байт в ОДНОМ кадре стека, и таких функций в tr_curve.cpp три. Защитник стека имеет смысл ровно там, где кадры такого размера.
- ПОРЯДОК: (1) сначала ЗАМЕРИТЬ цену по кадрам в секунду на стенде, а не включать вслепую — это правило дня 07.09: сначала линейка, потом число; (2) мутационная проверка делается тем же приёмом, что SND-06: тест с заведомым переполнением локального массива обязан упасть аварийно, а не тихо испортить соседа; (3) -D_FORTIFY_SOURCE требует оптимизации, то есть в debug-сборке его не будет — это надо написать рядом, а не обнаружить потом.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. git grep 'fstack-protector|_FORTIFY_SOURCE|Wformat-security|relro|-fPIE' по CMakeLists.txt и local.sh — 0 совпадений; единственное упоминание стека прежнее: CMakeLists.txt:454 -fsanitize=address -z stack-size=4000000.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Сверка 13.09: ни одного флага упрочнения в CMakeLists.txt; довод (кадры стека ~475 КБ в tr_curve.cpp) жив, файл теперь src/render/vulkan/tr_curve.cpp. Противоречий библии нет.
- 18.12: Включены флаги упрочнения ELF в CMakeLists.txt (-fstack-protector-strong, -Wformat-security, -D_FORTIFY_SOURCE=2 только в оптимизированных non-ASan сборках, PIE, -Wl,-z,relro,-z,now); добавлен hardening_test с fork-проверкой аварийного падения при переполнении буфера стека. Замер yavin1b p50: 0.172 -> 0.174 мс (в пределах шума, коммит 659c862c).
