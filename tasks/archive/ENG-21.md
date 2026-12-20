---
id: "ENG-21"
title: ".dfscript hot-reload в r_hotReload"
status: completed
tags: ["eng", "инструменты"]
completed_at: 2026-12-20
---

## Задача
.dfscript hot-reload в r_hotReload: сброс кэша скомпилированных скриптов и автоперезапуск активной dev-катсцены при сохранении
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** src/client/cl_hotreload.{h,cpp}; src/game/common/script/game_script.{h,cpp}; src/game/common/sim/g_svcmds.cpp; tests/hot_reload_test.cpp
- **Источник кода:** ours

## Заметки
- 20.12: Добавлен HotReloadKind::ScriptDfscript для script(s)/*.dfscript в cl_hotreload.{h,cpp}, команда dev_reloadscript в g_svcmds.cpp и DevHotReloadScript в game_script.cpp (сброс кэша программ VM + автоперезапуск активной dev-катсцены при правке её скрипта). Тест hot_reload_test расширен, гейт 8/8 PASS.
