---
id: "ANI-03"
title: "ROFF пишется TR_INTERPOLATE при обновлении раз в 100 мс"
status: cancelled
effort: s
tags: ["ani", "анимация"]
---

## Задача
ROFF пишется TR_INTERPOLATE при обновлении раз в 100 мс
- **§:** 3
- **Блокер:** железо
- **Источник:** гипотеза
- **Источник кода:** УСЛОВНО СНИМАЕТСЯ 08.09: ROFF с TR_INTERPOLATE уходит в glTF-клипы (MDL-07)

## Заметки
- Признак: тот же ROFF на пропе идёт гладко
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/game/g_roff.cpp:777 и :793 — "ent->s.apos.trType = TR_INTERPOLATE;" / "ent->s.pos.trType = TR_INTERPOLATE;" в ветке if(ent->client); пропы идут другой веткой — :807 и :817 "trType = TR_LINEAR;". Шаг обновления там же: g_roff.cpp:521 "roffs[num_roffs].mFrameTime = 100; // old school ones have a hard-coded frame time", g_roff.cpp:855 "ent->next_roff_time = level.time + roff->mFrameTime;".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «устарела», уверенность средняя. ОСНОВАНИЕ: ИСТ.КОДА 08.09: «УСЛОВНО СНИМАЕТСЯ: ROFF с TR_INTERPOLATE уходит в glTF-клипы (MDL-07)»; к тому же гипотеза с блокером «железо» стоит на двух копиях g_roff, которые свёл ARC-84 (6dc586e). ПРАВКА: Статус «снято»: поглощена MDL-07; критерий «клиент на ROFF двигается покадрово, без шага mFrameTime 100 мс» дописать в MDL-07.
