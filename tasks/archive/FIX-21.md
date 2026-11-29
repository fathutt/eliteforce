---
id: "FIX-21"
title: "Сила не передаётся в снапшоте, и cgame лезет за ней в память game"
status: cancelled
effort: m
tags: ["fix", "движок"]
---

## Задача
Сила не передаётся в снапшоте, и cgame лезет за ней в память game
- **Источник:** находка 25.08
- **Файл:** code/qcommon/msg.cpp:698
- **Источник кода:** ДУБЛЬ UI-73 08.09: «Сила не передаётся в снапшоте, cgame лезет в память game» и «сила и стиль меча до клиента не доходят — расширить playerState» — одна и та же задача с двух сторон. Живёт UI-73

## Заметки
- НАЙДЕНО 25.08 при разборе датапада. forcePowersKnown, forcePowerLevel[], forcePower и forcePowerMax объявлены в playerState_t (q_shared.h:1883-1893), но отсутствуют в playerStateFields[] (msg.cpp:698-775) - то есть НИКОГДА не передаются, и в cg.snap->ps на их месте нули. Весь код, которому они нужны - датапад и полоса Силы в HUD, - обходит это тем, что читает g_entities[0].client->ps, то есть память игрового модуля напрямую (cg_draw.cpp:131-190, cg_main.cpp:4185-4193). Работает исключительно потому, что в SP cgame и game живут в одном процессе. ПОЧЕМУ ЭТО НЕ КОСМЕТИКА: это блокирует и датапад на движке (UI-27), и колесо выбора (UI-19), и 'одну игру на каталог'. Починка дешёвая - добавить поля в таблицу дельты, - но ей нужна полоса: сегодня НИЧТО не сломается, если их снова выкинуть, потому что никто не читает их из снапшота.
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Сама дыра жива, но обоснование «это блокирует датапад (UI-27) и колесо выбора (UI-19)» больше не верно: обе вещи получили движковый API (code/api/datapad.h, code/api/loadout.h с CG_GET_DATAPAD_STATE/CG_GET_LOADOUT), который читает g_entities[0] на стороне игры и отдаёт готовую структуру. Ссылки на читателей сдвинулись: cg_main.cpp:4185-4193 сегодня — таблица строк описаний Силы, а полоса Силы в HUD читает cent->gent->client->ps (cg_draw.cpp:139). ДОКАЗАТЕЛЬСТВО: code/qcommon/msg.cpp:698 "static const netField_t playerStateFields[] =" — из силовых полей в таблице только :759 "{ PSF(forcePowersActive), 32}", forcePowersKnown/forcePowerLevel/forcePowerMax (q_shared.h:1883-1893) в ней по-прежнему отсутствуют; games/ja/cgame/cg_loadout.cpp:36-41 "NOT cg.snap->ps ... The Force fields are not delta-encoded - playerStateFields[] does not carry them ... FIX-21."
