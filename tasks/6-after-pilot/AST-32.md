---
id: "AST-32"
title: "Снять разбор wav/mp3 из src/audio и src/core/wav_parse.h"
status: pending
effort: m
tags: ["ast", "звук"]
dependencies: ["AST-21"]
phase: "5 Звук"
---

## Задача
Снять разбор wav/mp3 из src/audio и src/core/wav_parse.h — последним шагом, когда стенд получит свою опору вместо ретейла (RETAIL-FREE)
- **Блокер:** AST-21
- **Источник:** ревью 23.09
- **Файл:** src/audio/snd_mem.cpp, src/audio/snd_dma.cpp, src/audio/snd_music.cpp, src/audio/snd_codec.cpp, src/core/wav_parse.h
- **Эпик: разбор:** снос разбора wav/mp3 - последним

## Заметки
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: выделена из AST-21. По RETAIL-FREE загрузчики уходят последними: сегодня DET-03/04 читают ретейловые файлы.
