---
id: "FIX-02"
title: "g_roff.cpp:566 — mLerp целочисленным делением, -4% скорости"
status: completed
effort: s
tags: ["fix", "дефекты"]
---

## Задача
g_roff.cpp:566 — mLerp целочисленным делением, -4% скорости
- **§:** 5
- **Источник:** найдено попутно

## Заметки
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Целочисленное деление заменено на 1000.0f/(float), тип mLerp — float, и найденные "-4% скорости" из заметки уже переписаны в комментарий у объявления поля. То же самое в games/jo/game/g_roff.cpp:346 и games/jo/game/g_roff.h:96. ДОКАЗАТЕЛЬСТВО: games/ja/game/g_roff.cpp:566 — "roffs[num_roffs].mLerp = 1000.0f / (float)LittleLong(hdr->mFrameRate);"; поле стало вещественным: games/ja/game/g_roff.h:93-96 — "// an integer is 16 where the answer is 16.67 - a ROFF whose frame time does // not divide 1000 played about four percent slow and clicked at every // snapshot as the interpolation caught up. / float mLerp;".
