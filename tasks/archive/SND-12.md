---
id: "SND-12"
title: "Сделать пул 3D-источников OpenAL и снести snd_mix/dma.buffer"
status: completed
effort: m
tags: ["snd", "звук"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Перевести аудио на пул позиционных 3D-источников OpenAL (listener, attenuation, стримы музыки и роликов), снести софтовый микшер snd_mix.cpp и dma.buffer, сохранив pVoiceEnvelope и s_initsound 0
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/platform/openal/al_sound.cpp, src/audio/snd_dma.cpp, src/audio/snd_mix.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения SND-11 (утечка pVoiceEnvelope и alGetError уже закрыты в FND-125).
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12): оформить OpenAL music streaming source с чистым PCM-колбэком, чтобы в SND-13 (dfmusic / Audio-iMUSE) вертикальный миксер стемов подключался без переделки бэкенда.
- 13.12: перевели аудио на однопоточный пул 3D-источников OpenAL Soft (src/platform/openal/al_sound.{h,cpp}: AL_LINEAR_DISTANCE_CLAMPED 0.0254 м/ед., Doppler=0, HRTF=OFF, output limiter=ON, 64 источника с вытеснением по приоритету/дистанции, 2 потоковых источника музыки с чистым PCM-колбэком под SND-13 dfmusic + отдельный raw-источник роликов), декод SFX напрямую в AL_FORMAT_MONO16, непрерывное сопровождение лупов, снесены src/audio/snd_mix.cpp и dma.buffer/s_rawsamples[], сохранены pVoiceEnvelope/S_VoiceRung и s_initsound 0; добавлен snd_openal_test (--null/--wave-pan/--wave-music, мутация переворота up-оси красная rc=8); commit 55c0d7b6

## Итог
- Коммит: `55c0d7b6`.
- Реализован однопоточный движково-независимый 3D-пул OpenAL Soft (`src/platform/openal/al_sound.{h,cpp}`, 64 позиционных источника, `AL_LINEAR_DISTANCE_CLAMPED` `0.0254 м/ед.`, Doppler=0, HRTF=OFF, output limiter=ON, стомп и вытеснение по приоритету/дистанции), 2 потоковых источника музыки с чистым PCM-колбэком под `SND-13` (`dfmusic`) и выделенный raw-источник роликов (`S_RawSamples`/`S_RawReset`).
- Полностью снесены `src/audio/snd_mix.cpp`, `dma.buffer` и `s_rawsamples[]`; сохранены `pVoiceEnvelope`/`S_VoiceRung` и детерминированный путь `s_initsound 0`.
- Проверки: `san`+`release` (0 новых warning), `snd_openal_test` (`--null` 28/28, `--wave-pan` 7/7, `--wave-music` 7/7; мутация переворота up-оси красная `R=0.0000 L=0.4563 rc=8`), гейт `9/9 PASS` вкл. `smokepak`/`noassets`/`smokecutscene`/`smokejocutscene`.
