---
id: "VOL-10"
title: "Опознать и погасить ретейловые «короба» света"
status: completed
effort: s
tags: ["vol", "туман"]
---

## Задача
Опознать и погасить ретейловые «короба» света
- **§:** 24.3
- **Блокер:** VOL-09
- **Источник:** решение

## Заметки
- Иначе новый свет ляжет поверх старого фальшивого
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Работа уже в дереве: «короба» опознаются классификатором (плюс ручной ключ jkxLightVolume в tr_shader.cpp:2894), гасятся живым cvar-ом на этапе R_AddDrawSurf и печатаются по карте. Строку можно закрывать. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shader.cpp:4696 `static qboolean R_IsFakeLightVolume( void )` — классификатор по шести признакам, с замером «Jedi Academy 3391 materials -> 13, Jedi Outcast 1191 -> 0» (tr_shader.cpp:4658-4660); tr_main.cpp:1563 `if ( shader->fakeLightVolume && !r_fakeLightVolumes->integer ) return;`; cvar tr_init.cpp:1172 `{ &r_fakeLightVolumes, "r_fakeLightVolumes", "1", ... }`; отчёт tr_bsp.cpp:4087 R_ReportFakeLightVolumes.
