---
id: "FIX-23"
title: "vkUpdateDescriptorSets по набору, который занят командным буфером"
status: cancelled
effort: m
tags: ["fix", "рендер"]
phase: "1 Фундамент"
cancelled_at: 2026-11-30
---

## Задача
vkUpdateDescriptorSets по набору, который занят командным буфером
- **Источник:** находка 26.08
- **Файл:** src/render/vulkan/vk_image.cpp (vk_update_descriptor_set)
- **Источник кода:** ПОГЛОЩАЕТСЯ ДРУГОЙ ЗАДАЧЕЙ: то же, что FIX-22 — обновление занятого набора исчезает вместе с per-draw наборами
- **Эпик: разбор:** ошибка слоя валидации Vulkan - UB

## Заметки
- НАЙДЕНО 26.08 в его логе JK2: VUID-vkUpdateDescriptorSets-None-03047. Набор переписывается, пока командный буфер с ним в pending. Это ровно тот сорт нарушения, из-за которого драйвер потом падает в другом месте. Либо UPDATE_AFTER_BIND, либо набор на кадр.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/vk_image.cpp:1635 «vkUpdateDescriptorSets(vk.device, 1, &descriptor_write, 0, NULL);» — ни ожидания, ни версии на кадр; `grep -rn "UPDATE_AFTER_BIND" code/rd-vulkan/` не даёт ничего. Набор переписывается и при перезаливке изображения (vk_image.cpp:1838 «vk_update_descriptor_set( image, mip_levels > 1 ? qtrue : qfalse );»), и при смене фильтрации (vk_image.cpp:313).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Только путь и ссылка: нарушение VUID-vkUpdateDescriptorSets-None-03047 живо по сверке 27.08 (набор переписывается без версии на кадр, UPDATE_AFTER_BIND нет), ФАЙЛ со старым путём. ПРАВКА: открыто: ФАЙЛ → src/render/vulkan/vk_image.cpp (vk_update_descriptor_set); ИСТ.КОДА — поглощается bindless (новый ID BND-01), если тот не придёт раньше — набор на кадр или UPDATE_AFTER_BIND.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/vk_image.cpp (vk_update_descriptor_set)»
- АУДИТ 04.10 (audD\vulkan.md): новый путь - замена изображения в vk_create_image переписывает набор, ещё привязанный в предыдущем кадре (ролик меняет размер, пересборка куба неба); связано с FND-70.
- 30.11 (REG-CLEAN, MERGE -> FND-70): in-place vkUpdateDescriptorSets без UPDATE_AFTER_BIND (vk_image.cpp:2496) влито в FND-70. СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
