---
id: "PBR-02"
title: "Перевести vk.color_format в R16G16B16A16_SFLOAT"
status: completed
effort: l
tags: ["pbr"]
---

## Задача
Перевести vk.color_format в R16G16B16A16_SFLOAT
- **§:** 28
- **Источник:** решение

## Заметки
- Согласовать bloom, dglow, refraction, capture, screenmap
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Формат переведён и стал дефолтным; capture и screenmap согласованы (vk_instance.cpp:522-526, vk_attachments.cpp:450-455 берут vk.color_format). Хвост: комментарий vk_instance.cpp:308 «Two is not the default yet» протух, а vk.bloom_format всё ещё = vk.base_format.format (vk_instance.cpp:521), т.е. промежуточные цели блума остались 8-битными. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_instance.cpp:332-334 `vkGetPhysicalDeviceFormatProperties( physical_device, VK_FORMAT_R16G16B16A16_SFLOAT, &props ); if (...) return VK_FORMAT_R16G16B16A16_SFLOAT;` при r_hdr 2, а tr_init.cpp:1546 `{ &r_hdr, "r_hdr", "2", CVAR_ARCHIVE | CVAR_LATCH,` — это и есть значение по умолчанию; vk_bloom.cpp:118 «The colour buffer is RGBA16F, so the one pixel that comes back is four half floats» + vk_half_to_float.
