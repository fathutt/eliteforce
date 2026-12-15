---
id: "ENG-19"
title: "Быстрый захват катсцен (wait_ms, dev_screenshot, S_GetSampleLength off-audio"
status: completed
tags: ["eng"]
completed_at: 2026-12-15
---

## Задача
Быстрый захват катсцен (wait_ms, dev_screenshot, S_GetSampleLength off-audio, g_fastVoiceClock), пульт dev_cmd.cfg и Arkham-стиль субтитров UI-08
- **Источник:** art-to-engine-pipeline.md (P0-1, P1) + СЛОВО ВЛАДЕЛЬЦА 15.12
- **Файл:** assets/rml/subtitles.rml, src/ui/rml/cl_rml.cpp, src/ui/rml/cl_rml_font.cpp, src/core/cmd.cpp, src/audio/snd_dma.cpp, src/game/common/script/*, src/client/cl_hotreload.cpp

## Заметки
- 15.12: Реализованы wait_ms (Cbuf_AdvanceTime по симулированному usec), dev_screenshot() в dfscript (devMode && dev_capture), фикс S_GetSampleLengthInMilliSeconds при s_initsound 0 + s_nosound + g_fastVoiceClock, пульт dev_cmd.cfg + __dev_cmd_done в cl_hotreload.cpp, поддержка RmlUi FontEffect::shadow в cl_rml_font.cpp и редизайн субтитров UI-08 в стиле Arkham (без подложки и бордюра, inline спикер, тень). Гейт policy/release/tests(84/84)/smoke/smokejo зелёный.
