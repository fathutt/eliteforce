---
id: "FIX-06"
title: "r_vbo/r_fbo как cvar-ы вместо безусловного qtrue"
status: completed
effort: s
tags: ["fix", "графика"]
---

## Задача
r_vbo/r_fbo как cvar-ы вместо безусловного qtrue
- **§:** 5
- **Источник:** находка 5
- **Файл:** tr_init.cpp:1034
- **Пачка/находка:** пачка №1 · находка 5 | Quake3e · находка 5 · взять

## Заметки
- Потеря рычага: «выключи VBO и повтори» делит поиск пополам  Сверено 24.08: r_vbo зарегистрирован. r_fbo НЕ заведён СОЗНАТЕЛЬНО - решение записано в tr_init.cpp:1034, так что это не остаток работы.
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Обе половины закрыты: рычаг r_vbo заведён, а отсутствие r_fbo — записанное решение, а не недоделка (r_fbo больше нигде в дереве не встречается). Строку пора закрывать, а не держать в "частично". Ссылка в ФАЙЛЫ съехала: решение теперь на tr_init.cpp:1038-1041, регистрация — на 1042. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_init.cpp:1042 — "{ &r_vbo, \"r_vbo\", \"1\", CVAR_ARCHIVE_ND|CVAR_LATCH, \"keep world, Ghoul2 and mdv geometry in vertex buffers\" }"; tr_init.cpp:1038-1041 — "// r_fbo, which Quake3e also exposes, is deliberately NOT here: the only // branch that would render straight to the swapchain lives inside an // \"#if 0\" in vk_frame.cpp ... A dead knob is worse than an absent one."
