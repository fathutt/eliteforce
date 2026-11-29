---
id: "SHD-13"
title: "Выкинуть стенсильный буфер из формата глубины"
status: cancelled
effort: s
tags: ["shd", "тени"]
---

## Задача
Выкинуть стенсильный буфер из формата глубины
- **Источник:** решение 21.08
- **Источник кода:** ПОГЛОЩЕНА 08.09: стенсиль в формате глубины нужен старым теневым техникам; уходит вместе с ними по SHD-06

## Заметки
- В рендерере стенсиль теперь не читает НИКТО, но r_stencilbits 0 выключит cg_renderToTextureFX: геймкод JKA проверяет cgs.glconfig.stencilBits >= 4 как признак "буфер свободен", а теперь это признак "буфер вообще есть". Сначала починить проверку в геймкоде

Перенесено 25.08 из docs/backlog/tasks.tsv, который был вторым реестром и удалён; там эта строка была SHD-13.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_pipelines.cpp:922-925 "The stencil buffer had exactly one reader in this renderer - the shadow volumes - and it has none now. ... depth_stencil_state.stencilTestEnable = VK_FALSE;"; code/rd-vulkan/vk_attachments.cpp:304 "if ( glConfig.stencilBits > 0 )" (стенсиль всё ещё в формате глубины); shared/sdl/sdl_window.cpp:943 r_stencilbits Cvar_Get default "8"; games/ja/cgame/cg_players.cpp:4806 "if (cg_renderToTextureFX.integer && cgs.glconfig.stencilBits >= 4)" - проверка в геймкоде не починена.
