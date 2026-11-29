---
id: "FND-03"
title: "R_LoadSurfaces: после ParseMesh out->data указывает на глобал меньше"
status: completed
effort: s
tags: ["fnd", "загрузка"]
phase: "1 Фундамент"
---

## Задача
R_LoadSurfaces: после ParseMesh out->data указывает на глобал меньше srfGridMesh_t (global-buffer-overflow при чтении meshBounds) - 6 карт: t1_fatal, vjun1-3, yavin2, ns_hideout. Ретейловый путь BSP, но падает сегодня
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/vulkan/tr_bsp.cpp:2956
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R3). Тяжесть: порча памяти (чтение глобала). Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): чтение глобала в R_LoadSurfaces - t1_fatal, vjun1-3, yavin2, ns_hideout (6).
- СДЕЛАНО 05.10, коммит a27a64ff (в main). cullinfo берётся только у поверхности SF_GRID; пропущенный патч (SF_SKIP) - нет. Проверено на san: t1_fatal и vjun1 теперь грузятся (дальше у vjun1 - FND-07). Гейт: policy release tests smoke smokejo smokejonav - зелёный; smokenav красный и без правки (с 193489b1 и раньше) - строка BEN-106.
