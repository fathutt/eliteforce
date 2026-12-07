---
id: "VOL-05"
title: "Затенение слизи/лавы/болота и параметры жидкости из материала (.shader) вместо"
status: completed
effort: m
tags: ["vol", "вода"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Затенение слизи/лавы/болота и параметры жидкости из материала (.shader) вместо r_liquid*; маршрутизация через TYPE_LIQUID сделана
- **§:** 43.2
- **Источник:** решение
- **Источник кода:** ПРОВЕРЕНО: нет. Наша работа

## Заметки
- Параметры из .shader, а не из cvar-ов
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Маршрутизация появилась — слизь и лава уже классифицируются (liquidType_t) и идут через тот же TYPE_LIQUID, добавился ключ материала jkxLiquid. Не сделана вторая половина: во фрагментном шейдере различаются только «вода» и «водопад», а параметры так и берутся из r_liquid*, а не из .shader. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shader.cpp:2929-2937 `jkxLiquid <none|water|slime|lava|fall>` -> LIQUID_SLIME/LIQUID_LAVA/LIQUID_FALL; vk_shade_geometry.cpp:3247 `( tess.shader->liquidType != LIQUID_NONE && r_liquids->integer` -> TYPE_LIQUID (vk_shade_geometry.cpp:3453 `def.shader_type = TYPE_LIQUID;`). Но tr_local.h:780 «Only water is shaded today; the others are here so that the field is a kind rather than a boolean», и все параметры по-прежнему из cvar-ов: vk_shade_geometry.cpp:3549-3551 `uniform_global.liquid[1] = r_liquidWaveScale->value;` и далее r_liquidClarity/Foam/Refract/Caustic.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Маршрутизация сделана (liquidType_t, ключ материала, TYPE_LIQUID для slime/lava), не сделано затенение не-воды и параметры из материала (всё ещё r_liquid*); блокер VOL-03 закрыт. ПРАВКА: «Затенение слизи/лавы/болота и параметры жидкости из материала (.shader) вместо r_liquid*; маршрутизация через TYPE_LIQUID сделана». Состояние «частично».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Слизь, лава, болото через тот же TYPE_LIQUID»
- БЛОКЕР 24.09: было «VOL-03», стало «-» — блокер закрыт (ревью 23.09)
- 07.12: typed df3::dfm::LiquidKind (water/slime/lava/fall/swamp) and LiquidParams parsed directly from .dfm AST (bypassing ToShaderBody), HDR molten lava cracks (>1.0 bloom) + soft glowing slime + swamp presets; dfm_test + smokewater* + smokereference PASS, live taspir1 verified (0 VUID after vk_draw_dot/restore descriptor fix), commit 512c73cf
