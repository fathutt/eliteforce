---
id: "CIN-16"
title: "Отдельный звук пререндеренных катсцен"
status: completed
effort: s
tags: ["cin", "катсцены"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Отдельный звук пререндеренных катсцен (стемы music/sfx/voice, OpenAL master clock и .dfscript таймлайн кью/субтитров)
- **Источник:** Решение владельца 18.12.2026 (DF-Shared-AV-Spec 1.3-1.4)
- **Файл:** src/asset/cin_timeline.h; src/asset/cin_timeline.cpp; src/platform/openal/al_sound.cpp; src/audio/snd_dma.cpp; src/client/cl_cin.cpp
- **Источник кода:** ours

## Заметки
- 18.12: Реализован Вариант 2 — беззависимый парсер/раннер таймлайна src/asset/cin_timeline.{h,cpp}, до 3 потоковых OpenAL-стемов (music/sfx/voice) с синхронным стартом alSourcePlayv и мастер-часами AL_SAMPLE_OFFSET, таймлайн движковых кью и субтитров UI-08 поверх CA_CINEMATIC, ключи movies.* (audio_music/audio_sfx/audio_voice/timeline), обновлена спека DF-Shared-AV-Spec.md §1.3-1.4 и оставлены записки для DF1/DF2 (from-df3-18-12.md).
