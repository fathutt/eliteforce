---
id: "AMG-06"
title: "Снести tools/migrate/ и ретейловый BSP-путь (RETAIL-FREE)"
status: pending
effort: m
tags: ["amg", "ассеты"]
phase: "3 Данные"
dependencies: ["PIL-03", "WLD-07"]
---

## Задача
Удалить одноразовый tools/migrate/ и ретейловый путь загрузки BSP (tr_bsp.cpp, cm_load.cpp) после полного перехода на .dfw
- **Блокер:** PIL-03, WLD-07
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/migrate/, src/render/vulkan/tr_bsp.cpp, src/core/cm_load.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «2. снимаем и закрываем с выносом»): финальный хвост RETAIL-FREE, выделенный при закрытии AMG-01.
