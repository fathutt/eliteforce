---
id: "FIX-43"
title: "Ошибка \"Couldn't find item for weapon\" называла поле, пустое ровно в том случае"
status: completed
effort: s
tags: ["fix", "движок"]
---

## Задача
Ошибка "Couldn't find item for weapon" называла поле, пустое ровно в том случае, для которого она написана
- **Источник:** находка 15.09
- **Файл:** games/{jo,ja}/cgame/cg_weapons.cpp
- **Пачка/находка:** 8a3ff65

## Заметки
- ДИАГНОСТИКА, КОТОРАЯ НЕ ДИАГНОСТИРУЕТ. CG_RegisterWeapon печатала weaponData[weaponNum].classname и больше ничего, а у оружия без предмета обычно нет и строки в weapons.dat; таблица же вовсе без поля weaponclass (стенд пишет только weapontype и weaponmodel) оставляет classname пустым У ВСЕХ. В логе получалось "Couldn't find item for weapon " — предложение, которое существует ради имени, и имени в нём нет. Копия той же ошибки в игровом модуле (bg_misc.cpp) номер печатала всегда — поэтому заметка в make_item_tables.py может цитировать "Couldn't find item for weapon 27" и сказать, что это WP_SCEPTER. Теперь номер печатают обе, classname остаётся рядом в кавычках, чтобы пустой был виден пустым. ЦЕНА ОТСУТСТВИЯ НОМЕРА: одна пересборка, чтобы узнать 17.
