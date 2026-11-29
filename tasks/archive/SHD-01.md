---
id: "SHD-01"
title: "Цель vk.shadowMap: только глубина, рядом со screenMap"
status: completed
effort: m
tags: ["shd", "тени"]
---

## Задача
Цель vk.shadowMap: только глубина, рядом со screenMap
- **§:** тени
- **Источник:** решение

## Заметки
- Стадия 1 из 5
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Цель уже создана: одна depth-only картинка без стенсиля, SAMPLED, живёт в vk.shadowMap рядом со screenMap. Строку можно закрывать. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_attachments.cpp:322-341 "static void create_shadow_attachment(...)" с "desc.usage = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;" и "vk_add_attachment_desc( vk.shadowMap.depth_image, ..., VK_IMAGE_ASPECT_DEPTH_BIT, ...)"; структура vk.shadowMap объявлена в code/rd-vulkan/vk_local.h:904-926, ровно рядом со struct screenMap (vk_local.h:965-975).
