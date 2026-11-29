---
id: "PBR-06"
title: "FindLightingStage: запасной лайтмап + перенос флага dlight"
status: completed
effort: s
tags: ["pbr"]
completed_at: 2026-09-08
---

## Задача
FindLightingStage: запасной лайтмап + перенос флага dlight
- **§:** 28
- **Источник:** находка 25
- **Пачка/находка:** Quake3e · находка 25 · взять, глазами на ретейле

## Заметки
- Смотреть глазами, не на фикстуре
- СВЕРКА 27.08 по дереву cd9d076: НЕ ПРОВЕРИТЬ. ДОКАЗАТЕЛЬСТВО: код, о котором речь, на месте — code/rd-vulkan/tr_shader.cpp:4223-4225 `// 7. special case ... use the only available lighmap` / `if ( selected < 0 /*&& whiteImage >= 0*/ && lightmap >= 0 ) { selected = lightmap; }` и :4230 `stages[selected].bundle[0].dlight = 1;`, перенос флага — FindLightingBundle (tr_shader.cpp:4239 «Set shader.lightingStage and shader.lightingBundle depending from marked .dlight field»). Правильность выбора стадии — это картинка на ретейл-картах, читаемая глазами; блокер «ретейл» в силе.
- 08.09 ПЕРЕОЦЕНКА — РАЗБЛОКИРОВАНО: На наших данных решается прямо.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «сделана по факту», уверенность средняя. ОСНОВАНИЕ: Сверка 27.08: код, о котором строка (запасной лайтмап tr_shader.cpp:4223-4225 и перенос флага dlight :4230, FindLightingBundle), уже в дереве; держала её только проверка «глазами на ретейле», а по BENCH-PIC-01 внешний вид оценивает владелец, это не работа строки. ПРАВКА: Статус сделано: «код в дереве (сверка 27.08, tr_shader.cpp FindLightingStage/FindLightingBundle); оценка вида — владельцем по BENCH-PIC-01». Если нужна проверка — утверждение (печать числа шейдеров, где сработал запасной лайтмап), отдельной строкой.
