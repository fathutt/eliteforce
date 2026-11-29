---
id: "FND-21"
title: "G_ReadSessionData: цикл strtok пишет за forceUsed/weaponUsed"
status: completed
effort: s
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
---

## Задача
G_ReadSessionData: цикл strtok пишет за forceUsed/weaponUsed
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/common/game/g_session.cpp:193-216
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S12; рабочий ключ S12). Тяжесть: порча памяти. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- СДЕЛАНО 05.10, коммит 05ccbfec (в main). Циклы strtok в G_ReadSessionData ограничены NUM_FORCE_POWERS / WP_NUM_WEAPONS. Проверка - полосы сохранения/загрузки обеих игр (пишут и читают все эти пути); мутацией не доказано: на стенде нет подделанного сейва (заводить ли - вместе с фаззерами, шаг C аудита). Гейт: local.sh policy release tests smoke smokejo smokesave smokejosave smokereplay smokejoreplay - зелёный (смена формата - повтор policy release smokesave smokejosave, зелёный).
