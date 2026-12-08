---
id: "MIG-19"
title: "Перевести саблю на RT_SABER (core, HDR glow, trail) и снести дубль"
status: pending
effort: m
tags: ["mig", "миграция"]
phase: "m06-fx-atmo"
dependencies: ["MIG-04"]
---

## Задача
Реализовать RT_SABER (процедурный core, HDR glow под bloom, ribbon-trail, dlight), снести RT_SABER_GLOW и дубль сабли в меню cl_saber.cpp
- **Блокер:** MIG-04
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** src/render/vulkan/tr_surface.cpp, src/game/common/cgame/cg_players.cpp, src/client/cl_saber.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «9. по остальному ок»): срез 2/2 разбиения MIG-04, блокер MIG-06 снят.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): снят блокер MIG-15; влита FX-14 — один фликер-скаляр на клинок за кадр, эмиссионная палитра под HDR bloom без ретейл-шейдеров.
