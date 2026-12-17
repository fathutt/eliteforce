---
id: "SND-13"
title: "Реализовать общую 3-проектную библиотеку адаптивной музыки dfmusic (Audio-iMUSE) вместо dms.dat"
status: completed
effort: m
tags: ["snd", "звук"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Написать чистую беззависимую C++20-библиотеку dfmusic (~500-700 LOC, без кода TFE, на базе stb_vorbis и src/core/dfscript.{h,cpp}) по docs/SHARED/DF-Shared-Audio-iMUSE.md v1.2: синхронный по-сэмпловый PCM-микс 2-3 вертикальных OGG-стемов в один OpenAL streaming source, горизонтальная квантизация по double-тактам + мостики/хвосты, стингеры, 6 состояний с гистерезисом COMBAT (5-8 с), авто-даккинг под речь (-3..-6 дБ), манифест @version 1 / @kind music, сериализация в сейв + ctest; заменить snd_music.cpp и dms.dat в DF3
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 13.12 (DF-Shared-Audio-iMUSE.md v1.2)
- **Файл:** src/audio/dfmusic.h; src/audio/dfmusic.cpp; src/audio/snd_music.cpp; src/audio/snd_dma.cpp; tests/
- **Источник кода:** ours

## Заметки
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12: «со всем согласен»): спецификация зафиксирована в docs/SHARED/DF-Shared-Audio-iMUSE.md (v1.2), записки DF1/DF2 temp/df{1,2}/from-df3-13-12.md обновлены; забирает на себя замену dms.dat из FMT-17, чтобы не переписывать музыку дважды.
- 17.12: Реализована чистая беззависимая C++20-библиотека адаптивной музыки dfmusic (src/audio/dfmusic.{h,cpp}) по DF-Shared-Audio-iMUSE.md v1.2: поддержка @version 1 / @kind music + @include + @extend %base в dfscript.{h,cpp}, синхронный по-сэмпловый PCM-микс вертикальных стемов (Stream 0, 0.000 мс дрейфа), точная double-сетка тактов (92 BPM / 48 kHz), горизонтальная квантизация с хвостами/мостиками и оверлейными стингерами (Stream 1), 6 состояний (включая DM_TENSION/DM_SETPIECE), гистерезис COMBAT, авто-даккинг под речь (-3..-6 дБ) от активных голосовых слотов OpenAL, сериализация/восстановление состояния с плавным фейд-ином; подключена в snd_dma.cpp, удалены snd_music.{h,cpp}, dms.dat (51 манифест перенесён в data/{ja,jo}/music/*.dfscript) и последний потребитель CGenericParser2 (удалены src/core/GenericParser2.{h,cpp} и легаси .efx-парсер из FxScheduler/FxTemplate); покрыто tests/dfmusic_test.cpp (RED->GREEN, 43/43). Требуется проверка владельца на слух (BEN-105).
