---
id: "ARC-64"
title: "Изгой не переведён на интерфейс ICARUS"
status: completed
effort: m
tags: ["arc", "архитектура"]
---

## Задача
Изгой не переведён на интерфейс ICARUS: Q3_DebugPrint против Df3Game()->DebugPrint
- **Источник:** находка 15.09
- **Файл:** games/jo/game/: g_target.cpp, g_client.cpp и ещё восемь
- **Пачка/находка:** 14edfc3, 2d594ef

## Заметки
- ПОЛОВИНА СДЕЛАНА 15.09: 356 вызовов Q3_DebugPrint(WL_X, ...) -> Df3Game()->DebugPrint(IGameInterface::WL_X, ...), из них 343 в Q3_Interface.cpp. ПЕРЕД свёрткой сверены перечисления: WL_e Изгоя (games/jo/icarus/icarus.h) и IGameInterface::e_DebugPrintLevel (games/shared/icarus/IcarusInterface.h) совпадают значение в значение (ERROR=1, WARNING, VERBOSE, DEBUG) — перенумерация тихо переклассифицировала бы все 356 сообщений. Поведение не меняется и потому, что CDf3GameInterface::DebugPrint у Изгоя ПЕРЕАДРЕСУЕТ в Q3_DebugPrint, который держит проверку уровня и раскраску. Четырём файлам понадобился Q3_Interface.h вместо локального extern; в g_target.cpp включение было, но ЗАКОММЕНТИРОВАНО, с запиской, что из-за этого локальное объявление обязано остаться. Убрано 480 расходящихся строк, 456 из них в Q3_Interface.cpp (5065 -> 4609). ⚠ ВТОРАЯ ПОЛОВИНА — НЕ ПЕРЕИМЕНОВАНИЕ, и в ней ДВА ВОПРОСА К ТЕБЕ. ICARUS_ValidEnt и ICARUS_InitEnt стоят свободными функциями в g_ICARUS.cpp с 14 вызывающими; Академия перенесла их тела в CDf3GameInterface как ValidEntity и InitEntity. (1) У Изгоя ValidEnt пишет ent->script_targetname = ent->targetname — ПСЕВДОНИМ указателя, у Академии G_NewString(...) — КОПИЯ. Это разное время жизни, а не написание. (2) Академическая InitEntity объявлена bool, но возвращает false НА ОБОИХ путях, то есть значение бессмысленно; брать ли bool вместе с этим.
- ВТОРАЯ ПОЛОВИНА СДЕЛАНА 15.09 (2d594ef), ARC-64 ЗАКРЫТ. ICARUS_ValidEnt и ICARUS_InitEnt переехали в CDf3GameInterface как ValidEntity и InitEntity, восемь вызывающих переписаны, Df3Game() теперь встречается в 10 файлах Изгоя вместо ноля. ДВА ТВОИХ РЕШЕНИЯ, оба к Академии: (1) script_targetname = targetname у Изгоя — ПСЕВДОНИМ указателя, два поля на одном буфере на всю жизнь сущности; взят академический G_NewString, то есть КОПИЯ. (2) академическая InitEntity объявлена bool и возвращает false НА ОБОИХ путях — значение бессмысленно, ни один вызывающий его не читает; взято как есть, странность записана у определения. Изгойский assert(iICARUS) сохранён — у Академии его нет. ⚠ ПОЛОСА ПОЙМАЛА НАСТОЯЩУЮ ОШИБКУ: ICARUS_PrecacheEnt не была объявлена в g_icarus.h (её звали только изнутри g_ICARUS.cpp строкой ниже определения), первая сборка упала именно на этом. ОСТАЛОСЬ на потом: ICARUS_AssociateEnt и ICARUS_PrecacheEnt тоже стоит увести в класс, как у Академии (AssociateEntity/PrecacheEntity).
