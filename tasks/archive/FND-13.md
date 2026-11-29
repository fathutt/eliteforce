---
id: "FND-13"
title: "ReadGEntities: номер сущности из сейва без границ, цикл j!=iEntIndex может уйти"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
---

## Задача
ReadGEntities: номер сущности из сейва без границ, цикл j!=iEntIndex может уйти за массив
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/game/g_savegame.cpp:1088-1117; jo 878-903
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S3; рабочий ключ S3). Тяжесть: порча памяти. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит b2c63a8d (в main). ReadGEntities обеих игр: номер строго больше предыдущего и меньше MAX_GENTITIES, иначе G_Error. Проверка - полосы сохранения/загрузки обеих игр (пишут и читают все эти пути); мутацией не доказано: на стенде нет подделанного сейва (заводить ли - вместе с фаззерами, шаг C аудита). Гейт: local.sh policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay - зелёный (смена формата - повтор policy release smokesave smokejosave, зелёный).
