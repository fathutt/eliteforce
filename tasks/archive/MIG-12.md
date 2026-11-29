---
id: "MIG-12"
title: "2D-слой -> aspect-aware immediate UI"
status: completed
effort: l
tags: ["mig", "миграция"]
---

## Задача
2D-слой -> aspect-aware immediate UI
- **§:** ф6
- **Блокер:** UI-01
- **Источник:** роадмап §5.5

## Заметки
- Виртуальные 640x480 ломают маски на широких экранах
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. 2D-слой уже aspect-aware: есть два пространства (SPACE2D_FRAME/SPACE2D_SCREEN) через RE_Set2DSpace, glconfig_t::virtualWidth и якоря CG_AnchorX/CG_HudAnchorRight, а маски бинокля и LA-очков рисуются во frame-пространстве и на широких экранах не растягиваются. Строка описывает уже выполненную работу. ДОКАЗАТЕЛЬСТВО: games/ja/cgame/cg_draw.cpp:2142-2145 "// A picture, so it keeps its shape and is fitted rather than smeared across the window. CG_FrameSpace(); CG_DrawPic( 0, 0, 640, 480, cgs.media.binocularMask ); CG_HudSpace();"; code/rd-vulkan/vk_shade_geometry.cpp:61-65 "SPACE2D_FRAME keeps the virtual screen's own proportions ... on 21:9 the stretch is seventy-eight per cent wider than it was drawn"; games/ja/cgame/cg_drawtools.cpp:552-557 CG_ScreenWidth через glconfig.virtualWidth и :565-573 CG_AnchorX.
