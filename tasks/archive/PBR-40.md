---
id: "PBR-40"
title: "s_gammatable и ветка !deviceSupportsGamma && !fboActive мертвы при живом FBO"
status: completed
effort: s
tags: ["pbr", "рендер"]
---

## Задача
s_gammatable и ветка !deviceSupportsGamma && !fboActive мертвы при живом FBO - выкинуть вместе с 2*intensity^gamma на цвете динамического света

## Заметки
- СВЕРКА 02.09 ПО ДЕРЕВУ d8bdd6d: СДЕЛАНО, и сделано давно. s_gammatable в дереве нет вовсе - остались только два упоминания в комментарии code/rd-vulkan/vk_image_process.cpp:28-46, который перечисляет все три мёртвые ветки и объясняет, почему каждая была недостижима (vk.fboActive ставится в qtrue на старте и не снимается никогда). Ветка 2*intensity^gamma на цвете динамического света тоже снята - см. комментарий в vk_set_light_params, vk_shade_geometry.cpp:2171. r_gamma теперь специализационная константа в gamma.frag, overbright сложен в экспозицию тоновой кривой.
