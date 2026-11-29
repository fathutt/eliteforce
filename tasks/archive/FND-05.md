---
id: "FND-05"
title: "Изгой: alertEvents[-1] в NPC_behavior.cpp:577 и AI_Jedi.cpp:4604"
status: completed
effort: s
tags: ["fnd", "ии"]
phase: "1 Фундамент"
---

## Задача
Изгой: alertEvents[-1] в NPC_behavior.cpp:577 и AI_Jedi.cpp:4604 (artus_topside, ns_starpad, yavin_courtyard, bespin_platform) - номер события тревоги -1 без проверки
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/jo/game/NPC_behavior.cpp:577, AI_Jedi.cpp:4604
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R5). Тяжесть: выход за границы. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- ПОДТВЕРЖДЕНО ПОВТОРОМ A2 05.10 (59 одиночных карт, сборка san на c6e07ce9): alertEvents[-1] - artus_topside, ns_starpad, yavin_courtyard (NPC_behavior.cpp:577), bespin_platform (AI_Jedi.cpp:4604).
- СДЕЛАНО 05.10, коммит bb222565 (в main). Jedi_CheckDanger обеих игр и ветка NPC_behavior Изгоя проверяют alertEvent >= 0; скан обеих игр нашёл ровно эти три непроверенных места. Проверено на san: bespin_platform до выхода, artus_topside дальше упирается в FND-113. Гейт: policy release tests smoke smokejo smokejonav - зелёный; smokenav красный и без правки (с 193489b1 и раньше) - строка BEN-106.
