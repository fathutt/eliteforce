---
id: "AMG-06"
title: "Снести tools/migrate/ и ретейловый BSP-путь (RETAIL-FREE)"
status: pending
effort: m
tags: ["amg", "ассеты", "owner"]
phase: "m02-world-maps"
dependencies: ["WLD-07"]
---

## Задача
Удалить одноразовый tools/migrate/ и ретейловый путь загрузки BSP (tr_bsp.cpp, cm_load.cpp) после полного перехода на .dfw
- **Блокер:** WLD-07, слово владельца
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/migrate/, src/render/vulkan/tr_bsp.cpp, src/core/cm_load.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «2. снимаем и закрываем с выносом»): финальный хвост RETAIL-FREE, выделенный при закрытии AMG-01.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (вехи M1–M10 и перекройка JA)): добавлен блокер AMG-05, чтобы не снести tools/migrate/ до переноса 58 карт.
- 15.12 (cab6ba78..7317b9bb, -14,824 LOC): весь рантаймовый BSP/patch рендерер и коллизия (tr_bsp.cpp, tr_curve.cpp, cm_patch.*, cm_polylib.*, cm_bsp_check.*, RBSP-ветка cm_load.cpp), CI тест-комнаты и fs_cdpath/-retail снесены. Остался только tools/migrate/ (оставлен до финализации кампании JA).
