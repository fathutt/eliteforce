---
id: "PRF-01"
title: "Прогнать быстрый профиль на железе при макс-настройках и защитить от 32x SSAA+MSAA"
status: completed
effort: s
tags: ["prf", "производительность"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
После FIX-13 (DF3_VK_TRACE=OFF) снять профиль через com_profile 1 на реальной GPU при выкрученной панели настроек и не допускать случайного стека r_ext_supersample 1 + r_ext_multisample 8 (=32x сэмплов)
- **Источник:** заявка
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: Tracy (BSD-3) — гибридный сэмплирующий профилировщик, зоны, кадры, GPU по Vulkan
- **Эпик: разбор:** затык на максимуме; замер -> 2 Стенд?
- **Файл:** src/client/cl_options.cpp; src/render/vulkan/

## Заметки
- Заявка пользователя 24.08: выкрутил всё в отладочной панели, игра начала троттлить; на уточнение - "fps тоже заметно просел". ПЕРВАЯ ГИПОТЕЗА БЫЛА НЕВЕРНА и записана, чтобы её не выдвинули заново: "vsync 3 = кадр раз в три обновления = 20 к/с" - это значение из OpenGL. На Vulkan (vk_swapchain.cpp:192) 0 immediate, 1 FIFO, 2 FIFO_RELAXED, 3 MAILBOX; mailbox не режет частоту, он её сглаживает. См. UI-14: подписи в панели врут. ЧТО ПРОВЕРЯТЬ НА САМОМ ДЕЛЕ, по одному, а не пачкой: r_ext_multisample 8x (8x MSAA на полном проходе), PBR втроём (normal+specular+cubemap), тени с PCF 4, bloom и dynamic glow одновременно. Сначала бесплатное: r_debugView мог остаться на непустом виде - их двадцать три, часть считает полный проход.
- СВЕРКА 27.08 по дереву cd9d076: НЕ ПРОВЕРИТЬ. Ничего не устарело — просто это замер на железе пользователя; из контейнера (lavapipe) цифры бессмысленны. ДОКАЗАТЕЛЬСТВО: все названные тумблеры на месте и в панели: code/client/cl_options.cpp:23 `{ "r_shadowMapPCF", "shadow filter", "0 1 2 4", "hard 1 2 4",`, :31 `{ "r_bloom",`, :33 `{ "r_DynamicGlow",`, :44 `{ "r_ext_multisample", "msaa", "0 2 4 8", "off 2x 4x 8x",`, :73-79 normal/specular/cubeMapping. code/rd-vulkan/tr_init.cpp:832-841 `static const char *debugViewNames[] = { "off", … "ibl" };` — ровно 23 элемента, как и сказано.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Замер на железе владельца по одному тумблеру, всё названное в панели на месте; профилировщик для этого уже есть (PRF-02: зоны, перцентили, GPU-зоны). Противоречий с ONE-MODE нет.
- 30.11 (REG-CLEAN): кандидат №1 — DF3_VK_TRACE=ON в Release (FIX-13: validation layer + 85 fopen). Сначала выключить его, потом профилировать.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач): «оставляем на быстрый замер»): сжато до S; FIX-13, UI-14, PRF-02 закрыты.
- 18.12: кодовая защита от 32x SSAA+MSAA внедрена (src/core/aa_budget.h: потолок <=8x эффективных сэмплов в vk_init.cpp + live-пересчёт в tr_cmds.cpp + взаимное разведение в cl_options.cpp + aa_budget_test 37/37; гейт smokemsaa/smokermlsettings/smokeprofile PASS). Остался только 5-секундный замер com_profile 1 на RTX 3070 владельца.
- 18.12: защита от 32x SSAA+MSAA внедрена (aa_budget.h + vk_init.cpp + tr_cmds.cpp + cl_options.cpp + aa_budget_test 37/37) и снят профиль com_profile 1 на RTX 3070 (MSVC Release, 2560x1440, макс. настройки 4096 PCF4 + GTAO + Bloom + ACES + SSR): yavin1b 8x MSAA -> frame p50=5.47ms / gpu=5.77ms (183 FPS, cpp_new=0); yavin1b SSAA=1+MSAA=8 (5120x2880, capped->2x) -> frame p50=16.85ms / gpu=16.86ms (59.4 FPS); coruscant PBR 8x MSAA -> frame p50=1.38ms / gpu=4.44ms (225 FPS, 0 allocs).
