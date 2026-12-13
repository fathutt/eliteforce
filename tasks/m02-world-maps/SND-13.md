---
id: "SND-13"
title: "Реализовать общую 3-проектную библиотеку адаптивной музыки dfmusic (Audio-iMUSE) вместо dms.dat"
status: pending
effort: m
tags: ["snd", "звук"]
phase: "m02-world-maps"
dependencies: ["SND-12"]
---

## Задача
Написать чистую беззависимую C++20-библиотеку dfmusic (~500-700 LOC, без кода TFE, на базе stb_vorbis и src/core/dfscript.{h,cpp}) по docs/SHARED/DF-Shared-Audio-iMUSE.md v1.2: синхронный по-сэмпловый PCM-микс 2-3 вертикальных OGG-стемов в один OpenAL streaming source, горизонтальная квантизация по double-тактам + мостики/хвосты, стингеры, 6 состояний с гистерезисом COMBAT (5-8 с), авто-даккинг под речь (-3..-6 дБ), манифест @version 1 / @kind music, сериализация в сейв + ctest; заменить snd_music.cpp и dms.dat в DF3
- **Блокер:** SND-12
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 13.12 (DF-Shared-Audio-iMUSE.md v1.2)
- **Файл:** src/audio/dfmusic.h; src/audio/dfmusic.cpp; src/audio/snd_music.cpp; src/audio/snd_dma.cpp; tests/
- **Источник кода:** ours

## Заметки
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12: «со всем согласен»): спецификация зафиксирована в docs/SHARED/DF-Shared-Audio-iMUSE.md (v1.2), записки DF1/DF2 temp/df{1,2}/from-df3-13-12.md обновлены; забирает на себя замену dms.dat из FMT-17, чтобы не переписывать музыку дважды.
