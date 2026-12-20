---
id: "ENG-22"
title: "Команда dev_dump_frame <out.json>"
status: completed
tags: ["eng", "инструменты"]
completed_at: 2026-12-20
---

## Задача
Команда dev_dump_frame <out.json>: JSON-инспектор кадра (камера, DoF, экспозиция/EV, счётчики рендера/VRAM, активная катсцена, 2D экранные боксы актёров)
- **Источник:** Штурм 20.12.2026 (агентский комбайн + DoF/квиксейвы)
- **Файл:** src/core/frame_inspector.h; src/render/common/tr_public.h; src/render/vulkan/tr_init.cpp; src/game/common/cgame/cg_consolecmds.cpp; tests/frame_inspector_test.cpp
- **Источник кода:** ours

## Заметки
- 20.12: Реализована команда dev_dump_frame [out.json] (devMode 1): чистый хелпер src/core/frame_inspector.h (проекция 3D AABB -> 2D с near-plane клиппингом и JSON-сериализатор), телеметрия рендера RE_GetFrameTelemetry (экспозиция/EV, счётчики кадра, VRAM, debugView, IBL), экспорт активной катсцены и видимых актёров. Покрыто frame_inspector_test, гейт 8/8 PASS.
