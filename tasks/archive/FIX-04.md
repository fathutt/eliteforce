---
id: "FIX-04"
title: "tools/ci/check_vulkan_baseline.py:116, tools/verify/verify.py:30"
status: completed
effort: s
tags: ["fix", "ci"]
completed_at: 2026-09-24
---

## Задача
tools/ci/check_vulkan_baseline.py:116, tools/verify/verify.py:30, tools/verify/selftest.py:251 сравнивают maxBoundDescriptorSets с 11 — брать VK_DESC_COUNT; по ONE-MODE полосы по умолчанию гонять PBR-путь, fastlight — отдельной полосой; стадия PBR в local.sh
- **§:** 5
- **Источник:** найдено попутно
- **Пачка/находка:** 09ca1f50
- **Источник кода:** УСЛОВНО СНИМАЕТСЯ 08.09: maxBoundDescriptorSets 8 < 11 — следствие числа наборов дескрипторов. BND-01 (bindless) убирает наборы на отрисовку; проверить, останется ли нехватка

## Заметки
- ВНИМАНИЕ 27.08: порог «11 наборов» мёртв (VK_DESC_COUNT 6, bef0438), PBR-ветка headless НЕ выключается и у неё есть полоса JKX_SMOKE_PBR. Осталась узкая часть: полоса не в списке стадий local.sh, и три инструмента всё ещё сравнивают с 11 — tools/ci/check_vulkan_baseline.py:116, tools/verify/verify.py:30, tools/verify/selftest.py:251.
- Либо поднять лимит в тесте, либо явная отметка в отчёте
- СВЕРКА 27.08 по дереву cd9d076: ПРОТУХЛА. Порог 11 мёртв: пять PBR-текстур сложены в один set с биндингами, VK_DESC_COUNT теперь 6, а захардкоженная 11 заменена на константу в vk_init.cpp:836. Lavapipe отдаёт 8 >= 6, так что PBR-ветка headless больше НЕ отключается и структурно покрыта. Отдельно: инструменты про это ещё не знают — tools/ci/check_vulkan_baseline.py:116 всё ещё "if ... int(sets) < 11", tools/verify/verify.py:30 и tools/verify/selftest.py:251 тоже держат 11; их и надо править. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/global.h:46-54 — "// Bindings are not scarce in the same way, so the same five images at // VK_DESC_PBR cost one set and the count comes down to six. ... #define VK_DESC_COUNT 6"; code/rd-vulkan/vk_init.cpp:830-836 — "The layout uses sets 0 through 9 and VK_DESC_COUNT says 10; this asked for // 11 ... /
- vk.maxBoundDescriptorSets < VK_DESC_COUNT".
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Посылка «PBR-ветка не покрыта headless» неверна: порог 11 мёртв (VK_DESC_COUNT 6), полоса PBR есть (PBR-11 закрыт). Остались три инструмента, сравнивающие с 11, и то, что полоса PBR не в стадиях local.sh; по ONE-MODE PBR — основной путь, а стенд по умолчанию просит fastlight. ПРАВКА: Новая формулировка: «tools/ci/check_vulkan_baseline.py:116, tools/verify/verify.py:30, tools/verify/selftest.py:251 сравнивают maxBoundDescriptorSets с 11 — брать VK_DESC_COUNT; по ONE-MODE полосы по умолчанию гонять PBR-путь, fastlight — отдельной полосой; стадия PBR в local.sh». Разм. S.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «PBR-ветка структурно не покрыта headless (maxBoundDescriptorSets 8 < 11)»
- РЕШЕНИЕ ВЛАДЕЛЬЦА 24.09, дословно (BND-02): fastlight не нужен — отдельную полосу fastlight не заводить
- 24.09, d01ae835: fastlight удалён из рендерера (BND-02), полосы и так гоняли PBR; часть «PBR по умолчанию, fastlight отдельной полосой» отпала. Осталось: три инструмента сравнивают maxBoundDescriptorSets с 11 вместо VK_DESC_COUNT; стадия PBR в local.sh
- 24.09, 09ca1f50: check_vulkan_baseline.py читает VK_DESC_COUNT (6) из assets/shaders/glsl/global.h вместо 11; verify.py — текст ветки fastlight (только пакеты до BND-02). selftest.py не трогал: строка «needs 11» в нём — образец старого вывода. Стадия PBR в local.sh не нужна — все полосы и так PBR после BND-02
