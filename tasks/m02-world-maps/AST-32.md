---
id: "AST-32"
title: "Снять разбор wav/mp3 из src/audio и src/core/wav_parse.h"
status: pending
effort: s
tags: ["ast", "звук"]
phase: "m02-world-maps"
dependencies: ["AST-37", "PIL-03"]
---

## Задача
Снять разбор wav/mp3 из src/audio и src/core/wav_parse.h — последним шагом, когда стенд получит свою опору вместо ретейла (RETAIL-FREE)
- **Блокер:** PIL-03, AST-37
- **Источник:** ревью 23.09
- **Файл:** src/audio/snd_mem.cpp, src/audio/snd_dma.cpp, src/audio/snd_music.cpp, src/audio/snd_codec.cpp, src/core/wav_parse.h
- **Эпик: разбор:** снос разбора wav/mp3 - последним

## Заметки
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: выделена из AST-21. По RETAIL-FREE загрузчики уходят последними: сегодня DET-03/04 читают ретейловые файлы.
- 08.12: контентная AST-21 снята; снос декодеров wav/mp3 (RETAIL-FREE) переведён на блокер PIL-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «ставим после»): сжато до S, добавлен блокер AST-37; отсечка сразу после PIL-03 + AST-37 (как AMG-06).
