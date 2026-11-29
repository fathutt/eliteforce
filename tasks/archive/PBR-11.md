---
id: "PBR-11"
title: "PBR-путь на стенде не исполняется вообще"
status: completed
effort: m
tags: ["pbr", "стенд"]
---

## Задача
PBR-путь на стенде не исполняется вообще
- **Источник:** находка 25.08
- **Файл:** code/rd-vulkan/vk_init.cpp

## Заметки
- БЛОКЕР PBR-10, и он важнее самой заявки. vk.useFastLight включается, когда нет pushDescriptorAvailable, или maxBoundDescriptorSets < VK_DESC_COUNT, или нет normal/specular mapping (vk_init.cpp:822). На lavapipe, на котором крутится весь стенд, он включён - а vk_update_pbr_descriptor и вся PBR-ветка вылетают по этому же условию (vk_shade_geometry.cpp:1163). То есть НИ ОДНА полоса никогда не рисовала PBR, ни валидационный слой его не видел. Сначала надо, чтобы стенд его исполнял (программный растеризатор с push descriptor, либо путь без push descriptor), иначе любая правка PBR проверяется только глазами пользователя.
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Названный блокер устранён: лимит дескрипторных наборов больше не выключает PBR на lavapipe (8 ≥ 6), появилась отдельная полоса JKX_SMOKE_PBR и печать «lighting path = PBR / fastlight» (vk_init.cpp:855-872), на которую опирается tools/verify/verify.py:144. Строка ещё открыта: полоса не включена в список стадий, и кожа персонажа в ней не проверяется. ДОКАЗАТЕЛЬСТВО: пять текстур сведены в один пушимый набор — code/rd-vulkan/shaders/glsl/global.h:47-54 `#define VK_DESC_PBR 5 … #define VK_DESC_COUNT 6`, и в code/rd-vulkan/vk_shade_geometry.cpp:1150-1156 записано: «The five used to be five descriptor SETS … which put the layout at ten sets and switched the whole path off on every device that reports the common limit of eight - including the software rasteriser this project runs headless … They are one set with five bindings now». Условие в vk_init.cpp:836-838 теперь сравнивается с VK_DESC_COUNT (6), а не с 11, и стенд получил свою полосу: tools/verify/smoke_headless.sh:5607-5613 «That is fixed … So the default lane asks for fastlight, and PBR gets a lane of its own. JKX_SMOKE_PBR=1 turns it on».
