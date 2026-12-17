---
id: "FND-77"
title: "Пул дескрипторов фиксирован (~4096 наборов изображений), таблица изображений"
status: completed
effort: s
tags: ["fnd", "vulkan"]
phase: "m03-fnd-ci"
completed_at: 2026-12-17
---

## Задача
Пул дескрипторов фиксирован (~4096 наборов изображений), таблица изображений растёт без предела: исчерпание молчаливо, затем update по NULL-набору
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/vk_pipelines.cpp:116-151; vk_image.cpp:2481,2753
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\vulkan.md V-08; рабочий ключ V08). Тяжесть: падение драйвера. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): подтверждена S; после FND-71 уже ERR_FATAL вместо тихого NULL, но фиксированный пул ~12k против безлимитного tr.images жив.
- 17.12: Replaced fixed image sampler descriptor pool allocation with growable 4096-set pool chain (vk_desc_pool_chain.h, per-image/retired owning pool tracking, map-change overflow destroy + shutdown destroy, check_vk_objects clean, vk_desc_pool_chain_test).
