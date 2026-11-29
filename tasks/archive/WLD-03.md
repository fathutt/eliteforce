---
id: "WLD-03"
title: "r_mergeLightmaps — атласы лайтмапов"
status: completed
effort: l
tags: ["wld", "мир"]
---

## Задача
r_mergeLightmaps — атласы лайтмапов
- **§:** 48
- **Источник:** находка 3
- **Пачка/находка:** Quake3e · находка 3 · взять позже

## Заметки
- Шесть готовых функций у Quake3e, включено по умолчанию
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Атласы лайтмапов в дереве уже есть и включены безусловно для внутренних лайтмапов (tr.worldInternalLightmapping, tr_bsp.cpp:305) — все карты собираются в одну текстуру. Порт шести функций Quake3e не нужен, cvar'а r_mergeLightmaps нет (остались только закомментированные упоминания: tr_shader.cpp:4464, vk_shade_geometry.cpp:2319). ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_bsp.cpp:377-383 `tr.lightmapsPerAtlasSide[0] = lightmapsPerX; ... tr.lightmapAtlasSize[0] = tr.lightmapsPerAtlasSide[0] * LIGHTMAP_WIDTH;` / :384 `tr.numLightmaps = 1;` / :411 `va("_lightmapatlas%d", i)`
