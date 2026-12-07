---
id: "IBL-01"
title: "Diffuse IBL: подключить VK_DESC_PBR_IRRADIANCE"
status: completed
effort: m
tags: ["ibl", "pbr"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Diffuse IBL: подключить VK_DESC_PBR_IRRADIANCE
- **§:** ф8
- **Источник:** роадмап §6
- **Источник кода:** МЕЛКАЯ, ИСТОЧНИК НЕ НУЖЕН 08.09: подключить существующий VK_DESC_PBR_IRRADIANCE — проводка, цепочка IBL уже написана

## Заметки
- Бейк ГОТОВ (64², RGBA32F, 7 мипов), биндинг закомментирован в global.h:40. Главный визуальный разрыв PBR-режима
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: бейк готов - code/rd-vulkan/tr_backend.cpp:2063-2069 создаёт irradiance_image 64x64 IMGFLAG_CUBEMAP|IMGFLAG_MIPMAP VK_FORMAT_R32G32B32A32_SFLOAT (REF_CUBEMAP_IRRADIANCE_SIZE=64, tr_local.h:37); биндинг по-прежнему закомментирован, но переехал из global.h в code/rd-vulkan/shaders/glsl/gen_frag.tmpl:155 "//layout(set = 10, binding = 0) uniform samplerCube irradiance_texture;", и code/rd-vulkan/vk_init.cpp:831 подтверждает: "11, which is the count with the irradiance slot that is commented out". В global.h:47-53 набор PBR схлопнут в один сет с пятью биндингами, слота IRRADIANCE среди них нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Сверка 27.08 и 13.09 (через PBR-20): сэмплер irradiance закомментирован (gen_frag.tmpl:155), бейк готов. PBR-20 объявлен поглощённым IBL-01 — это дубль, закрывать надо PBR-20, а не эту строку.
- 07.12: 3aeebe6b: подключён VK_DESC_PBR_IRRADIANCE_BINDING (binding 5 в VK_DESC_PBR), починён полюсной NaN в irradiancecube.frag; lightgrid-modulated diffuse IBL применяется на динамических USE_LIGHT_VECTOR без двойного счёта GI в лайтмапах (СЛОВО ВЛАДЕЛЬЦА 07.12, вариант А).
