---
id: "AST-37"
title: "Починить фоллбэк .mp3 -> .ogg в snd_music.cpp и snd_dma.cpp"
status: completed
effort: xs
tags: ["ast", "звук"]
phase: "m02-world-maps"
completed_at: 2026-12-17
---

## Задача
Добавить фоллбэк на .ogg при подстановке расширения музыки/звука в src/audio/snd_music.cpp:174,180 и src/audio/snd_dma.cpp:2517,3005 с тестом
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/audio/snd_music.cpp, src/audio/snd_dma.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «1. контент снимаем»): единственный кодовый хвост, выделенный при снятии контентной AST-21.
- 17.12: Добавлен чистый хелпер df3::audio::ResolveMusicPath / BuildDynamicMusicPath (src/audio/snd_music_path.h) с фоллбэком .mp3 -> .ogg для динамической и фоновой музыки (snd_music.cpp, snd_dma.cpp); покрыто тестами в tests/snd_codec_test.cpp (RED->GREEN).
