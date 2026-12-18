---
id: "CIN-17"
title: "Перегнать последние 11 .roq в немые VP9 .webm + внешние .ogg (по схеме CIN-16) и"
status: completed
effort: m
tags: ["cin", "катсцены"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Перегнать последние 11 .roq в немые VP9 .webm + внешние .ogg (по схеме CIN-16) и выпилить RoQ-декодер 1999 года из cl_cin.cpp
- **Источник:** Аудит легаси 18.12.2026 + решение владельца
- **Файл:** src/client/cl_cin.cpp; data/jo/video/; data/ja/video/; games/*/game.dfscript
- **Источник кода:** ours

## Заметки
- 18.12: Перегнаны все 29 ретейловых .roq (15 JO + 14 JA) в немые VP9 Profile 0 .webm + 24 внешних 48 кГц Vorbis .ogg (CIN-16), прописаны в games/{jo,ja}/game.dfscript + data/{jo,ja}/game.dfscript (DF3_GAME_MAX_MOVIES=32), удалён RoQ-декодер 1999 года из cl_cin.cpp (-1649 LOC), Codec::Roq, roq_check.h, roq_check_test.cpp и все .roq из data/.
