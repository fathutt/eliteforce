---
id: "FIX-15"
title: "В предупреждение refEntity type … has no surface добавить имя модели"
status: completed
effort: s
tags: ["fix", "рендер"]
completed_at: 2026-09-24
---

## Задача
В предупреждение refEntity type … has no surface добавить имя модели
- **Источник:** находка 25.08
- **Файл:** src/render/vulkan/tr_surface.cpp, src/render/vulkan/tr_main.cpp
- **Пачка/находка:** 7f0af046

## Заметки
- В логе yavin1: 'WARNING: refEntity type 0 (RT_MODEL) has no surface in this renderer and will not be drawn'. Предупреждение наше, значит путь опознан, но что именно не доехало - не сказано. Добавить в сообщение имя модели: предупреждение, не называющее объект, нельзя проверить.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_surface.cpp:2129 `CL_RefPrintf( PRINT_ALL, S_COLOR_YELLOW "WARNING: refEntity type %i "` / :2130 `"(%s) has no surface in this renderer and will not be drawn\n",` / :2131 `type, RE_EntityTypeName( type ) );` - печатается номер и имя ТИПА, имени модели по-прежнему нет (то же и у второго места, code/rd-vulkan/tr_main.cpp:1800-1802).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Только путь: предмет жив (сверка 27.08: предупреждение печатает номер и имя типа, но не имя модели, в двух местах — tr_surface.cpp и tr_main.cpp), а ФАЙЛ указывает на code/rd-vulkan. ПРАВКА: открыто, та же задача: «В предупреждение refEntity type … has no surface добавить имя модели»; ФАЙЛ → src/render/vulkan/tr_surface.cpp, src/render/vulkan/tr_main.cpp.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan»
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «refEntity type 0 (RT_MODEL) has no surface - что-то не рисуется»
- 24.09, 7f0af046: предупреждение осталось одно (tr_surface.cpp, RB_SurfaceEntity default; в tr_main.cpp теперь другое — «type not known», про неизвестный тип). RT_MODEL: раз на хендл, а не на тип; имя файла, если модель зарегистрирована и не загрузилась; если хендл ничего не называет — origin, renderfx, шейдер и пустой ли Ghoul2-инстанс. Прочие типы — имя шейдера. Проверка на ретейле (/opt/retail/ja, стенд): yavin1 предупреждения больше не печатает; t1_sour печатает «model handle 0 names no model (272 registered); at 6600 -680 64, renderfx 0x0, shader (none), a Ghoul2 instance with no model in it» — сущность с пустым Ghoul2-инстансом во вступительной катсцене (npc_fakePlayerIntro/npc_fakeKyleIntro рядом по времени). Это НОВАЯ находка, не заведена отдельной строкой — кандидат на расследование.
