---
id: "FND-04"
title: "Изгой: combatPoints[-1] в NPC_combat.cpp:2777 (артус, cairn_reactor, kejim_base)"
status: completed
effort: s
tags: ["fnd", "ии"]
phase: "1 Фундамент"
---

## Задача
Изгой: combatPoints[-1] в NPC_combat.cpp:2777 (артус, cairn_reactor, kejim_base) - индекс точки боя -1 используется без проверки
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/jo/game/NPC_combat.cpp:2777
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R4). Тяжесть: выход за границы. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): combatPoints[-1] - artus_detention, artus_mine, cairn_reactor, kejim_base (4).
- СДЕЛАНО 05.10, коммит bb222565 (в main). NPC_ReserveCombatPoint/NPC_FreeCombatPoint обеих игр: id < 0 или >= numCombatPoints - отказ (была ещё и ошибка на единицу). Проверено на san: artus_mine, kejim_base доходят до выхода. Гейт: policy release tests smoke smokejo smokejonav - зелёный; smokenav красный и без правки (с 193489b1 и раньше) - строка BEN-106.
