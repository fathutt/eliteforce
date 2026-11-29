---
id: "STR-02"
title: "Вернуть предупреждения материалов на настоящий путь печати"
status: completed
effort: m
tags: ["str", "гейты"]
---

## Задача
Вернуть предупреждения материалов на настоящий путь печати
- **§:** 39
- **Источник:** находка 1
- **Пачка/находка:** Quake3e · находка 1 · взять + гейт

## Заметки
- 120 сообщений из tr_shader.cpp компилируются в ничто
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. предупреждения материалов переведены с vk_debug на CL_RefPrintf( PRINT_WARNING, ... ); оставшиеся 17 vk_debug в tr_shader.cpp — трассировка загрузки, не адресованная пользователю. Строка открыта, работа выполнена. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shader.cpp:223 `CL_RefPrintf( PRINT_WARNING, "WARNING: unknown blend mode '%s' in shader '%s', substituting GL_ONE\n", name, shader.name);` — таких строк в файле 144; запуск tools/ci/check_diagnostics.py: "OK: no user-facing diagnostic hides in the trace channel".
