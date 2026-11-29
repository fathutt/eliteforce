---
id: "SHD-07"
title: "Тени от солнца (CSM)"
status: completed
effort: l
tags: ["shd", "тени"]
---

## Задача
Тени от солнца (CSM)
- **§:** тени
- **Блокер:** SHD-05
- **Источник:** находка 29
- **Пачка/находка:** somaz · находка 29 · в очередь после динамических
- **Источник кода:** ПРОВЕРЕНО: ioquake3 code/renderergl2 (GPLv2), проверено 08.09 — shadowmask_fp/vp.glsl, shadowfill_fp/vp.glsl, каскады солнца в 9 файлах

## Заметки
- JKA интерьерная, солнце в коридоре не даёт ничего
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_init.cpp:272-277 регистрирует только r_shadowMapSize/r_shadowMap/r_shadowMapDebug/r_shadowMapBias/r_shadowMapPCF/r_shadowMapNormalOffset; grep по "cascade|CSM|sunShadow" в code/ не даёт ни одного совпадения; code/rd-vulkan/shaders/glsl/shadowmap.frag:24 "Push constants rather than specialization constants because the far plane is the light's radius and changes per light" — тень только от точечного источника.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «сделана по факту», уверенность высокая. ОСНОВАНИЕ: Каскадные тени солнца сделаны строкой PBR-43 (закрыта: деление фрустума, квантование сдвига, RB_ShadowMapTile по sunCascade, tests/sun_shadow_test.cpp, cvar-ы r_sunShadow*); сверка PBR-51 13.09 подтверждает «каскады есть (PBR-43)»; сверка самой SHD-07 от 27.08 старше. ПРАВКА: сделано: исполнено как PBR-43; блокер SHD-12 перевесить на PBR-43.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09, сквозной пункт: сделано под другим ID — PBR-43
