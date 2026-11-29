---
id: "LDR-08"
title: "pack_t: один unzFile на архив"
status: completed
effort: m
tags: ["ldr", "загрузчики"]
---

## Задача
pack_t: один unzFile на архив
- **§:** 45.5
- **Источник:** решение

## Заметки
- Два файла из одного pk3 портят друг другу поток zip
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. описанный дефект (два файла из одного pk3 портят друг другу поток zip) закрыт: общий хендл выдаётся ровно одному читателю, остальным открывается собственный. Есть tests/pk3_share_test.cpp. ДОКАЗАТЕЛЬСТВО: code/qcommon/files.cpp:213-216 в pack_t добавлено поле `fileHandle_t sharedUser;` — "One zip handle carries one position, so it can serve one reader at a time"; :1374 `const qboolean ownHandle = ( uniqueFILE
- pak->sharedUser != 0 ) ? qtrue : qfalse;` — второй читатель того же pk3 получает свой unzOpen, первый продолжает читать общий; :989-999 возврат общего хендла при закрытии.
