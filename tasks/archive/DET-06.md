---
id: "DET-06"
title: "Добавить шаг vid_restart посреди ленты в smoke_replay.sh"
status: completed
effort: xs
tags: ["det", "стенд"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Добавить шаг vid_restart посреди проигрывания ленты в tools/verify/smoke_replay.sh (сейв посреди ленты и Outcast уже работают в smokereplay/smokejoreplay, лента человека в DET-05)
- **Источник:** ревью 23.09
- **Файл:** tools/verify/smoke_replay.sh

## Заметки
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09, сквозной пункт: выделено из DET-03 по ревью. Outcast в sav_compare уже есть — smokejoreplay (формат 17, 23.09).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач): «оставляем xs»): сжато до XS, сняты закрытые блокеры BEN-113 и FND-89.
- 17.12: Added mid-tape vid_restart + post-restart df3_after_vid save in smoke_replay.sh/smoke_headless.sh and verified R_Init>=2 + byte-identical saves on smokereplay and smokejoreplay.
