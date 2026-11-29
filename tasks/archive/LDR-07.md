---
id: "LDR-07"
title: "MDXM/MDXA: поповерхностная проверка"
status: completed
effort: m
tags: ["ldr", "загрузчики"]
---

## Задача
MDXM/MDXA: поповерхностная проверка
- **§:** 45.5
- **Источник:** решение

## Заметки
- Смещения от начала массива, а не от файла
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. поповерхностная проверка написана (MDX_CheckModel), учитывает именно относительные смещения, привязана к настоящим структурам через static_assert в tr_cache.cpp:116-131 и покрыта tests/mdx_deep_test.cpp. Строка открыта зря. ДОКАЗАТЕЛЬСТВО: code/rd-common/mdx_check.h:67-72 "the second pass: the surface hierarchy and every LOD and surface of an MDXM, the bone table and every frame index of an MDXA, every surface and every triangle index of an MD3"; code/rd-common/mdx_check.cpp:611-627 смещения внутри поверхности сверяются с концом поверхности, а не файла: `if ( !MDX_Fits( ofsShaders, (long long)numShaders * MDX_MD3_SHADER, (size_t)surfEnd ) )`; вызывается из code/rd-vulkan/tr_cache.cpp:134.
