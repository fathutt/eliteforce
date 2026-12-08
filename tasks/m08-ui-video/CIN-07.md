---
id: "CIN-07"
title: "Перенести стек WebM + VP9 (libvpx) + Vorbis из DF1/DF2 без AV1"
status: pending
effort: m
tags: ["cin", "кадр"]
dependencies: ["CIN-06"]
phase: "m08-ui-video"
---

## Задача
Перенести готовый у DF1/DF2 стек декодирования WebM + VP9 (libvpx) + Vorbis (stb_vorbis) по DF-Shared-AV-Spec.md после CIN-06 (AV1/dav1d не тащить, оставить слот ID)
- **§:** 49
- **Блокер:** CIN-06
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО 08.09: dav1d (BSD-2-Clause) для AV1, libvpx (BSD-3-Clause) для VP8/VP9. Обе совместимы
- **Эпик: разбор:** второй кодек роликов; -> 3 Данные?
- **Файл:** src/client/cl_cin.cpp, third_party/

## Заметки
- Bink нельзя: GPLv2 не даёт линковать закрытую библиотеку
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/client/cl_cin.cpp:53-60 — единственный кодек всё ещё ROQ: "#define ROQ_QUAD 0x1000 / ROQ_QUAD_INFO 0x1001 / ROQ_CODEBOOK 0x1002 / ROQ_QUAD_VQ 0x1011"; grep по webm/vp8/vp9/av1/libvpx/dav1d/theora/ffmpeg по code/ и third_party/ — ноль совпадений, в third_party/ только dr_libs, gsl-lite, libjpeg-turbo, libpng, minizip, stb, vma, volk, zlib.
- ПОПРАВКА 05.09, СМ. AST-20: видео читается только из пака, ретейловые ролики не читаются вообще, декодеры старых форматов уходят из движка и не появляются в конвертере. Кадрирование и апскейл становятся работой авторинга, а не рантайма. Общий на три проекта формат - claude/DF-Shared-Formats.md.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 27.08: единственный кодек ROQ; dav1d/libvpx (BSD) совместимы с LIC-01, Bink отвергнут верно. Движковая половина к AST-07 (ролики в паке, ffmpeg офлайн) — не дубль.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): снят AV1/dav1d; перенос готового стека DF1/DF2 оценён в M.
