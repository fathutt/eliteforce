---
id: "LIM-08"
title: "⚠⚠ ДЫРКА: cm.numAreas растёт без потолка, а приёмник битов областей"
status: completed
effort: m
tags: ["lim", "лимиты"]
---

## Задача
⚠⚠ ДЫРКА: cm.numAreas растёт без потолка, а приёмник битов областей — byte[32]
- **Источник:** аудит лимитов 06.09
- **Файл:** code/qcommon/cm_load.cpp, code/qcommon/cm_test.cpp, code/qcommon/q_shared.h, code/server/server.h
- **Пачка/находка:** аудит лимитов 06.09; claude/DF3-Retail-Limits-Measured.md §3

## Заметки
- СДЕЛАНО, коммит c6b7b2d8 «An area bound that was arithmetic agreeing with itself», в main. Старая проверка была тавтологией: CMod_LoadLeafs растит cm.numAreas из тех же значений, против которых сравнивает, так что условие не могло стать истинным никогда. Теперь сравнение против MAX_MAP_AREAS - настоящего размера приёмника битов (byte[32] в CM_WriteAreaBits). [состояние в реестре было: «сделано 07.09»]
