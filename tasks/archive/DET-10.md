---
id: "DET-10"
title: "Лента: в заголовок хеш сборки, игра, argv; периодический CRC мира"
status: completed
effort: m
tags: ["det", "детерминизм"]
phase: "2 Стенд"
completed_at: 2026-12-06
---

## Задача
Лента: в заголовок хеш сборки, игра, argv; периодический CRC мира
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #23

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #23: серьёзность желательно; зона ядро; доказательство: `common.cpp:905-909, 1046-1049`; связано: DET-03.
- 01.12: записка DF1 from-df1-08-11-replay.md — единые правила REPLAY-01 (docs/SHARED/DF-Shared-Replay.md).
- 06.12: формат ленты переведён на journal.dfr (DF3R v2, REPLAY-01) с заголовком (buildHash GIT_TAG, gameId, полный неразобранный argv, hashStride) и периодическим CRC мира (player/entities/config) в SV_Frame с громким отказом по тику и части мира; добавлены journal_tape.h и journal_tape_test, обновлён smoke_replay.sh; проверено на san/release (JA 31-34/34 CRC, JO, CONTROL) и 3 живых мутациях, commit 5c3c1527
