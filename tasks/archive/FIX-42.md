---
id: "FIX-42"
title: "Общий перечень ITM_ дал bg_itemlist дыры В СЕРЕДИНЕ, и четыре обхода"
status: completed
effort: m
tags: ["fix", "геймплей"]
---

## Задача
Общий перечень ITM_ дал bg_itemlist дыры В СЕРЕДИНЕ, и четыре обхода останавливались на первой
- **Источник:** находка 15.09
- **Файл:** games/{jo,ja}/cgame/cg_weapons.cpp, game/g_spawn.cpp, game/g_items.cpp, game/bg_misc.cpp
- **Пачка/находка:** 6eee9ee

## Заметки
- ЭТО БЫЛА ПРИЧИНА КРАСНОЙ smokejo — ОДНА НА ТРИДЦАТЬ ПАДЕНИЙ. games/shared/game/g_items.h — общий перечень и ОБЪЕДИНЕНИЕ двух игр: в нём лежат академические ITM_CONCUSSION_RIFLE_PICKUP, ITM_JAWA_PICKUP, ITM_TUSKEN_RIFLE_PICKUP, ITM_TUSKEN_STAFF_PICKUP, ITM_SCEPTER_PICKUP, ITM_NOGHRI_STICK_PICKUP. bg_itemlist ИНДЕКСИРУЕТСЯ ЭТИМ ПЕРЕЧНЕМ (g_itemLoad.cpp кладёт каждое itemname в СВОЙ фиксированный слот), а items.dat называет только предметы своей игры. Значит у Изгоя слот 9 пуст, и ещё пять. Четыре обхода шли "пока у предмета есть classname" — раньше это значило конец списка, теперь значит слот 9: CG_RegisterWeapon (предмет оружия), G_CallSpawn (предмет по имени из карты), FinishSpawningItem (габариты и количество), FindItem — последний шёл до bg_numItems и отдавал пустой classname в Q_stricmp, который разыменовывает оба аргумента. СИМПТОМ: КАЖДАЯ загрузка карты у Изгоя умирала в cgame на "Couldn't find item for weapon 17" — это WP_STUN_BATON в слоте 14, на пять дальше дыры, регистрируемый до старта cgame в ClearRegisteredItems. Все кадры, которые полоса судила после этого, были кадрами главного меню: отсюда "небо смотрит не туда", отсутствующая модель, отсутствующий прицел и пустой HUD. НЕ АРТЕФАКТ СТЕНДА: в ретейловом items.dat Изгоя концуссии тоже нет, дыра в слоте 9 и там. Все четыре теперь идут до bg_numItems и перешагивают слот без classname.
