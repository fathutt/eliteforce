---
id: "SND-12"
title: "Сделать пул 3D-источников OpenAL и снести snd_mix/dma.buffer"
status: pending
effort: m
tags: ["snd", "звук"]
phase: "m01-slice-d2"
---

## Задача
Перевести аудио на пул позиционных 3D-источников OpenAL (listener, attenuation, стримы музыки и роликов), снести софтовый микшер snd_mix.cpp и dma.buffer, сохранив pVoiceEnvelope и s_initsound 0
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/platform/openal/al_sound.cpp, src/audio/snd_dma.cpp, src/audio/snd_mix.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения SND-11 (утечка pVoiceEnvelope и alGetError уже закрыты в FND-125).
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): оформить OpenAL music streaming source с чистым PCM-колбэком, чтобы в SND-13 (dfmusic / Audio-iMUSE) вертикальный миксер стемов подключался без переделки бэкенда.
