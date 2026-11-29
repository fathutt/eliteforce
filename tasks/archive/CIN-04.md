---
id: "CIN-04"
title: "ROQ: вписывание в 16:9 + cg_cinematicFit"
status: cancelled
effort: s
tags: ["cin", "кадр"]
---

## Задача
ROQ: вписывание в 16:9 + cg_cinematicFit
- **§:** 2.2
- **Источник:** решение
- **Источник кода:** СНЯТО 08.09: ROQ — ретейловый кодек. С CIN-07 (AV1/VP9) вписывание ROQ в 16:9 не нужно

## Заметки
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Механизм вписывания с центрированием и заливкой полей уже есть и ROQ через него идёт, но кадр вписывается в 4:3 (640/480), а не в 16:9, и cvar cg_cinematicFit не заведён. ДОКАЗАТЕЛЬСТВО: code/client/cl_cin.cpp:1640-1646 "static void CIN_FrameRect( float *x, float *y, float *w, float *h ) { const float frame = (float)SCREEN_WIDTH / (float)SCREEN_HEIGHT;" — вписывание в 4:3, не в 16:9; code/rd-common/tr_public.h:135-136 "0 for a picture fitted and centred with margins"; code/client/cl_scrn.cpp:346 SCR_FillFrameMargins. grep "cinematicFit" по code/games/assets — ноль попаданий.
- ПОПРАВКА 05.09, СМ. AST-20: видео читается только из пака, ретейловые ролики не читаются вообще, декодеры старых форматов уходят из движка и не появляются в конвертере. Кадрирование и апскейл становятся работой авторинга, а не рантайма. Общий на три проекта формат - claude/DF-Shared-Formats.md.
