---
id: "ARC-48"
title: "G_ParseAnimFileSet: у двух игр разные подписи загрузчика набора анимаций"
status: completed
effort: m
tags: ["arc", "движок"]
---

## Задача
G_ParseAnimFileSet: у двух игр разные подписи загрузчика набора анимаций
- **Блокер:** ARC-03
- **Источник:** находка 14.09
- **Файл:** games/{ja,jo}/game/g_misc_model.cpp, NPC_stats.cpp
- **Пачка/находка:** c9dba7c

## Заметки
- ВОПРОС ВЛАДЕЛЬЦУ, ТРИ ПУНКТА, все из g_misc_model.cpp. ПЕРВЫЙ, главный: qboolean G_ParseAnimFileSet(const char *filename, const char *animCFG, int *animFileIndex) у Изгоя против int G_ParseAnimFileSet(const char *skeletonName, const char *modelName=0) у Академии, где возврат — сам индекс, а отрицательный означает ошибку. Определения в NPC_stats.cpp каждой игры. Нормализовать — и чью брать? У Изгоя явный выходной параметр и никакой магии в возврате; у Академии на один аргумент меньше. ВТОРОЙ: Академия ЗАКОММЕНТИРОВАЛА RegisterItem(FindItem("item_bacta")) в misc_model_cargo_small, продолжая ронять бакту при разрушении ящика. Похоже на потерянный прекеш. Восстановить в обеих или оставить как у Академии? ТРЕТИЙ: Академия пишет it_ent->classname = G_NewString(gun->classname) со своим комментарием "copy it so it can be freed safely", Изгой присваивает чужой указатель. Похоже на НАСТОЯЩЕЕ исправление. Плюс мелочь без вопроса: QUAKED-метаданные для редактора, #MODELNAME= у Изгоя против model= у Академии.
- ЗАКРЫТО ЧАСТИЧНО 14.09. Владелец: "нормализовать, исправить — как считаешь правильным". ИСПРАВЛЕНО: (1) рэк с оружием отдавал предмету указатель на СВОЙ classname и освобождался раньше предмета — теперь копия через G_NewString, как у Академии; (2) у Академии был закомментирован RegisterItem(item_bacta), хотя misc_model_cargo_die бакту по-прежнему роняет — потерян был прекеш, раскомментировано; (3) const на SetMiscModelDefaults material и на LaunchItem origin/velocity, что сняло четыре приведения (float *) над vec3_origin; (4) QUAKED model= вместо #MODELNAME= — в нашем дереве этот комментарий не читает ничто, замерено грепом по tools/ и code/. НЕ СДЕЛАНО и вынесено в ARC-54: подпись G_ParseAnimFileSet. Вопрос был поставлен НЕВЕРНО — функции расходятся не подписью, а замыслом. g_misc_model.cpp: было 32 различающихся строки, стало 23.
