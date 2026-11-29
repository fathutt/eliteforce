---
id: "FND-02"
title: "Обработчик сигнала (Sys_SigHandler -> SV_Shutdown -> ShutdownGame) сам падает"
status: completed
effort: s
tags: ["fnd", "движок"]
phase: "1 Фундамент"
---

## Задача
Обработчик сигнала (Sys_SigHandler -> SV_Shutdown -> ShutdownGame) сам падает вызовом нулевого указателя в g_main.cpp:980 (JA) / 851 (JO): после ассерта/сигнала таблица gi уже пуста; первопричина в логе подменяется вторым падением
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/platform/sys/sys_main.cpp:848, src/game/{ja,jo}/game/g_main.cpp
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; прогон A2: все одиночные карты ретейла обеих игр на сборке san (Debug, ASan+UBSan, утечки), c1004\retail_san.sh, логи WSL /root/df3work/audA2; рабочий ключ R2). Тяжесть: падение в обработчике падения. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 288700af (в main, пуш из дерева владельца). Sys_SigHandler: SV_Shutdown раньше CL_Shutdown (порядок Com_Quit_f), сигнал печатается в stderr первым. Проверено на san: academy1, t1_rail, yavin1 - было «SEGV 0x0 в ShutdownGame», стало «Received signal 6, shutting down» без второго падения. Гейт: local.sh policy release tests smoke smokejo - зелёный.
