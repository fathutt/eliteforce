---
id: "AST-01"
title: "Возить свои .menu / mainMenu"
status: completed
effort: m
tags: ["ast", "ассеты"]
---

## Задача
Возить свои .menu / mainMenu
- **§:** 10.3
- **Блокер:** UI-09
- **Источник:** решение

## Заметки
- Отложено сознательно: переезжает на RmlUi
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Старый UI снесён, `mainMenu` отвечает наш собственный документ rml/main.rml из assets/rml, а отсутствие ретейловых `ui/menus.txt` и `.menu` перестало быть фатальным. Строку можно закрывать. ДОКАЗАТЕЛЬСТВО: code/client/cl_rml.cpp:4443-4448 `{ "mainMenu", "rml/main.rml" }, { "ingame", "rml/ingame.rml" }, { "datapad", "rml/datapad.rml" }, ...` code/client/cl_hudlayout.cpp:552-557 `if ( len <= 0 ) { // No interface data at all is a legitimate state - a build can ship without it` Каталог `code/ui` в дереве отсутствует; свои экраны лежат в assets/rml (main.rml, ingame.rml, settings.rml и далее).
