---
id: "SHD-19"
title: "Выпилить мёртвый Q3 .shader-парсер из tr_shader.cpp, удалить заглушку"
status: completed
effort: s
tags: ["shd", "рендер"]
phase: "m09-dist-release"
completed_at: 2026-12-18
---

## Задача
Выпилить мёртвый Q3 .shader-парсер из tr_shader.cpp, удалить заглушку tr_terrain.cpp и обновить протухший check smokepicmip
- **Источник:** Аудит легаси 18.12.2026
- **Файл:** src/render/vulkan/tr_shader.cpp; src/render/vulkan/tr_terrain.cpp; tools/verify/smoke_headless.sh
- **Источник кода:** ours

## Заметки
- 18.12: вырезан Q3 .shader-парсер (-1896 строк из tr_shader.cpp), удалён мёртвый tr_terrain.cpp, 58 фикстур смоука и динамические полосы переведены на .dfm, починен smokepicmip через picmip_probe.dfo.
