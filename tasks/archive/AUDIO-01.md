---
id: "AUDIO-01"
title: "Реставрация речи, эффектов и музыки EF1+EF2 по 3-профильному офлайн-конвейеру"
status: cancelled
effort: l
tags: ["audio", "аудио"]
phase: "m08-light-release"
cancelled_at: 2026-12-30
---

## Задача
Реставрация речи, эффектов и музыки EF1+EF2 по 3-профильному офлайн-конвейеру DF3 (DF3-Audio-Restore-Design.md, вне GPLv2-репо): profiles.yaml и автороутер EF1/EF2, метод катушек pack-reel/unpack-reel <=20 мин под Adobe Podcast Enhance v2 для чистых диалогов (с проверкой дрейфа <=24 сэмпла, 100 мс suppression guard и точностью до сэмпла под .dfls), локальный GPU-профиль fx_voice (Apollo-Universal + FLowHigh BigVGAN 48k) для Боргов/радио/инопланетян/стонов и passthrough 48 кГц OGG (BS.1770-4 + LOOPSTART/LOOPLENGTH + ogg_verify) для SFX и музыки
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 29.12: «все ок, заводим. по AUDIO-01 смотри реализацию пайплайна и метод "катушек" у df3. я бы еще, наверное, добавил задачу на процедурную мимику, эмоции, взаимодействие npc с тач-панелями итд - так как у нас большой упор на кинематографичность катсцен»

## Заметки
- 29.12: офлайн-конвейер собран вне GPLv2-репо в /mnt/f/eliteforce/tools/audio_restore/ (profiles_ef.yaml, ef_audio_pipeline.py, README.md); пройден selftest (0-sample oggdec libvorbisfile верификация, восстановление лага +3 сэмпла, 100 ms suppression guard, passthrough OGG) и полный аудит всех 15 457 файлов корпуса (ef_audio_audit.json: EF1 3 017 dialogue / 939 fx_voice / 4 553 passthrough; EF2 4 727 dialogue / 977 fx_voice / 1 244 passthrough). Готов к упаковке <=20 мин WAV-катушек под Adobe Podcast Enhance v2 — ждём подтверждение владельца на старт прогона и выгрузку катушек.
- 30.12: Перенесено в выделенную арт/дизайн-сессию /home/ivan/eliteforce-art (/mnt/f/eliteforce/temp/art/art-queue.md; готовый офлайн-конвейер /mnt/f/eliteforce/tools/audio_restore/ прилинкован как audio_restore/) по решению владельца 30.12 («давай отделим задачи по арту и дизайну в отдельную сессию, а тут оставим только инженерку» -> «подтверждаю»).
