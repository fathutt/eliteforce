---
id: "SND-11"
title: "Добавить ALC_EXT_EFX реверберацию зон с сухим фоллбэком"
status: completed
effort: m
tags: ["snd", "звук"]
phase: "m01-slice-d2"
completed_at: 2026-12-13
---

## Задача
Подключить зонную реверберацию ALC_EXT_EFX поверх 3D-источников OpenAL (SND-12) с безопасным сухим фоллбэком и оставить записку DF2 (FMT-63)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #28

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #28: серьёзность важно; зона звук; доказательство: `al_sound.cpp:23-53, 257-275` [П]; связано: SND-01.
- СЛОВО ВЛАДЕЛЬЦА 26.10 (развилка 3, архитектура звука): «переходим на позиционные» — шаг 2 SND-01: источник на канал, EFX.
- 27.10: записки DF2 26–27.10: у DF2 один бэкенд OpenAL с пулом источников и alGetError, позиционные 3D-источники есть, EFX НЕ сделан (FMT-63): реверберация — пресетом EFX полем сектора в .src уровня, без ALC_EXT_EFX — сухой звук, не отказ; готовой схемы EFX нет — кто первый, тот пишет записку. HRTF: у нас ALSOFT_EMBED_HRTF_DATA уже OFF (work/df3engine/CMakeLists.txt:1127) — набор Apache-2.0 не встраивается (LIC-01) — сверено 27.10.
- 30.11 (REG-CLEAN, влито SND-08 и поглощена FND-88): 0 .eax в ретейле, снос snd_mix.cpp, липсинк уже закрыт DET-04; учесть alGetError() в Release и pVoiceEnvelope.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на SND-12 (M, 3D-пул OpenAL и снос snd_mix) -> SND-11 (M, EFX реверберация).
- 13.12: добавлена зонная реверберация ALC_EXT_EFX (src/platform/openal/al_efx.h — 12 канонических пресетов + маппер зон; al_sound.{h,cpp} — динамическая загрузка через alGetProcAddress, ALC_MAX_AUXILIARY_SENDS=1, AL_EFFECT_EAXREVERB с фоллбэком на AL_EFFECT_REVERB и безопасным сухим фоллбэком, плавная 0.35с интерполяция, 2D/музыка/ролики сухие; ключевое слово reverb в sound/sound.txt, подводный оверрайд inwater, cvars s_reverb/s_reverbGain/s_reverbPreset); добавлены тесты snd_openal_wave_efx_test / snd_openal_wave_dry_test (мутация снятия aux-send красная RMS=0.00000 rc=8) и тест reverb в amb_sets_test; оставлена записка DF2 (FMT-63) в temp/df2/from-df3-13-12.md; commit 452f3ad6

## Итог
- Коммит: `452f3ad6`.
- Реализована зонная реверберация `ALC_EXT_EFX` (`src/platform/openal/al_efx.h`, `al_sound.{h,cpp}`): 12 канонических пресетов (`none`/`room`/`corridor`/`hall`/`hangar`/`cave`/`sewer`/`canyon`/`forest`/`outdoor`/`underwater`/`metal`), динамическая загрузка через `alGetProcAddress`, `AL_EFFECT_EAXREVERB` с фоллбэком на `AL_EFFECT_REVERB` и безопасным сухим фоллбэком, плавная 0.35 с интерполяция зон, сухие 2D/UI/музыка/ролики, оверрайд `inwater`, ключевое слово `reverb` в `sound/sound.txt`, cvars `s_reverb`/`s_reverbGain`/`s_reverbPreset`.
- Записка DF2 (`FMT-63`) добавлена в `temp/df2/from-df3-13-12.md` (п. 9).
- Проверки: `san`+`release` (0 новых warning), `san ctest` `81/81 PASS` (вкл. `snd_openal_wave_efx_test` / `snd_openal_wave_dry_test`, мутация снятия aux-send красная `tailRms=0.00000 rc=8`, `amb_sets_test` `40073/40073`), 18-ступенчатый гейт `B2-SND` `18/18 PASS` (`48s WALL`), живой `san --null-gpu` `ja/yavin1b` с реальным ретейл-аудио (`rc=0`, `64` 3D-источника, `15 played`, `42 music refills`, EFX `"outdoor"`, `13.8 MB` WAV, `0` OpenAL/ASan/UBSan ошибок).
