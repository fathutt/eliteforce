---
id: "PBR-01"
title: "Тонмаппинг: цепочка автоэкспозиции + кривая"
status: completed
effort: l
tags: ["pbr"]
---

## Задача
Тонмаппинг: цепочка автоэкспозиции + кривая
- **§:** 28
- **Блокер:** PBR-02
- **Источник:** находка 28
- **Пачка/находка:** somaz · находка 28 · взять цепочку; ACES у них НЕ подключён

## Заметки
- ACES у somaz НЕ подключён; обе кривые в одном файле
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Цепочка «замер яркости -> экспозиция -> кривая» построена и покрыта лейном JKX_SMOKE_TONEMAP (smoke_headless.sh:9312-9371). Утверждение «ACES у somaz НЕ подключён» уже неактуально — ACES реализован здесь. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/tonemap.frag:52 `vec3 toneMapHable( vec3 x )` и :61 `vec3 toneMapACES( vec3 x )` — обе кривые в одном файле, ACES написан сам (Narkowicz, tonemap.frag:42-45); автоэкспозиция целиком: vk_bloom.cpp:168 `void vk_tonemap_exposure( void )`, :199 `target = r_autoExposureKey->value / lum;`, :217 сглаживание, cvar-ы tr_init.cpp:1065-1081 (r_autoExposure, Key, Speed, Min, Max), push-констанда в vk_bloom.cpp:505.
