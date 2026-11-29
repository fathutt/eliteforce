---
id: "FND-06"
title: "Академия: animations[-1] в cg_players.cpp:1283 (t1_danger, t2_trip) - анимация"
status: completed
effort: s
tags: ["fnd", "анимация"]
phase: "1 Фундамент"
---

## Задача
Академия: animations[-1] в cg_players.cpp:1283 (t1_danger, t2_trip) - анимация -1 индексирует таблицу
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/cgame/cg_players.cpp:1283
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R6). Тяжесть: выход за границы. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит f4ab9675 (в main, пуш из дерева владельца). anim < 0 больше не читается как «та же анимация», обе игры. После FND-01 стрелял на всех картах с катсценой; проверено на san: academy1, t1_rail, yavin1, hoth2, t1_danger, t2_trip - нет. Гейт: local.sh policy release tests smoke smokejo - зелёный.
