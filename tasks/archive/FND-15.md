---
id: "FND-15"
title: "Тихий ретейловый путь GCLI остался, а copy_retail_gclient_to_current перепутал"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
---

## Задача
Тихий ретейловый путь GCLI остался, а copy_retail_gclient_to_current перепутал смещения src/dst и читает за стековым объектом; по правилу ретейловый сейв - громкий отказ
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/game/g_savegame.cpp:830-893
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S5; рабочий ключ S5). Тяжесть: порча памяти + нарушение правила. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит b2c63a8d (в main). Ретейловый путь GCLI и copy_retail_gclient_to_current удалены: клиентский чанк чужого размера - G_Error «saves from the retail game are not read». Формат сейва 24. Проверка - полосы сохранения/загрузки обеих игр (пишут и читают все эти пути); мутацией не доказано: на стенде нет подделанного сейва (заводить ли - вместе с фаззерами, шаг C аудита). Гейт: local.sh policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay - зелёный (смена формата - повтор policy release smokesave smokejosave, зелёный).
