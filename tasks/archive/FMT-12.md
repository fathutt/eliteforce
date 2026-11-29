---
id: "FMT-12"
title: "Одна раскладка: `Install-Layout.md` ↔ `files.cpp` ↔ `data/{shared,jo,ja}`"
status: cancelled
effort: m
tags: ["fmt", "данные"]
phase: "3 Данные"
cancelled_at: 2026-11-30
---

## Задача
Одна раскладка: `Install-Layout.md` ↔ `files.cpp` ↔ `data/{shared,jo,ja}`
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #13

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #13: серьёзность важно; зона данные; доказательство: `files.cpp:4284-4301`, Install-Layout; связано: FMT-10.
- 30.11 (REG-CLEAN, MERGE -> FMT-10): дубль сверки раскладок 26.10 #13 влит в FMT-10. СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
