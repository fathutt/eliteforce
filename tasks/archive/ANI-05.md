---
id: "ANI-05"
title: "События анимации, привязанные к модели, НЕ СРАБАТЫВАЮТ у вариантов NPC в Academy"
status: completed
effort: s
tags: ["ani", "анимация"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
События анимации, привязанные к модели, НЕ СРАБАТЫВАЮТ у вариантов NPC в Academy: регистрация штампует каталог модели, воспроизведение сравнивает с NPC_type
- **Источник:** AUD-02, PR OpenJK #1333 (и #1310), issue #1287
- **Файл:** src/game/common/cgame/cg_players.cpp; src/game/common/sim/NPC_stats.cpp; src/game/common/sim/g_shared.h
- **Пачка/находка:** AUD-02 07.09; JACoders/OpenJK#1333, #1310, #1287
- **Эпик: разбор:** сломанное: события анимации у вариантов NPC

## Заметки
- НАЙДЕНО В ЧУЖОМ PR И ПОДТВЕРЖДЕНО У НАС ПОСТРОЧНО С ОБОИХ КОНЦОВ.
- РЕГИСТРАЦИЯ штампует событие КАТАЛОГОМ МОДЕЛИ: games/ja/game/NPC_stats.cpp:1242 G_ParseAnimFileSet(strippedName, modelName) -> :1194 G_ParseAnimationEvtFile(0, modelName, fileIndex, ..., true) -> :840 «if (modelSpecific) { hstring modelName(eventsDirectory); modelIndex = modelName.handle(); }» -> :521 animEvents[curAnimEvent].modelOnly = modelIndex.
- ВОСПРОИЗВЕДЕНИЕ сравнивает с NPC_type: games/ja/cgame/cg_players.cpp:1269 «hstring myModel = g_entities[entNum].NPC_type;» с комментарием прямо в нашем исходнике «apparently NPC_type is always the same as the model name???» — и :1285 «if (animEvents[i].modelOnly==0
- animEvents[i].modelOnly==myModel.handle())».
- Для stormtrooper2 NPC_type это stormtrooper2, а каталог модели — stormtrooper; ручки hstring разные, и КАЖДОЕ событие, специфичное для модели, пропускается. События с modelOnly==0 играют по-прежнему, поэтому это выглядит как «часть звуков пропала», а не как «звуков нет».
- ЧЕСТНАЯ ПРАВКА, ПОХОЖЕ, НА ДРУГОМ КОНЦЕ, чем у апстрима: имя модели есть на сущности и во время воспроизведения — renderInfo_t::modelName[32] (games/ja/game/g_shared.h:208, union с legsModelName), и NPC_stats.cpp:2580 уже регистрирует из ri->legsModelName. Сравнивать надо с ТЕМ, ЧТО ШТАМПОВАЛА РЕГИСТРАЦИЯ. Апстрим вместо этого протаскивает NPC_type ВНУТРЬ парсера — и его первая попытка (#1310) сломала невариантного штурмовика, о чём написано в описании #1333.
- ПЕРЕД ТЕМ КАК БРАТЬ: нужна фикстура с ДВУМЯ моделями на одном скелете, где событие есть только у одной, и проверка, что событие срабатывает у ОБЕИХ. Без неё это правка без падающей проверки за спиной. Отдельная опасность — усечение renderInfo_t::modelName до 32 байт.
- OUTCAST ЭТОГО НЕ КАСАЕТСЯ: modelOnly в games/jo не встречается ни разу, у его animFileSet_t вместо animevent_t лежит animsounds_t.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. Все четыре ссылки попадают точно: NPC_stats.cpp:1242, :1194, :840, :521; воспроизведение — cg_players.cpp:1269 и :1285.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Дефект подтверждён построчно, но «перед тем как брать: нужна фикстура с двумя моделями на одном скелете» противоречит слову владельца 21.09: свои фикстуры не строим при наличии реальных данных — варианты NPC Академии есть в /opt/retail/ja. Пути старые (games/ja/… → src/game/ja/…). ПРАВКА: Новая формулировка: проверка — ретейловые данные Академии (/opt/retail/ja): NPC-вариант на общем скелете, событие модели срабатывает у обоих, утверждение по журналу/миру, не по кадру. Файлы: src/game/ja/cgame/cg_players.cpp, src/game/ja/game/NPC_stats.cpp, src/game/ja/game/g_shared.h; связать с ARC-54.
- ФАЙЛ 24.09 по ревью 23.09: было «games/ja/cgame/cg_players.cpp, games/ja/game/NPC_stats.cpp, games/ja/game/g_shared.h»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): подтверждена S, после ARC-54 баг затрагивает обе игры (JA и JO), обновлены пути.
- 17.12: G_LoadAnimFileSet записывает очищенное имя каталога модели в renderInfo.modelName; cg_players.cpp резолвит modelOnly через DF3_ResolveAnimEventModelDir (src/core/anim_model_dir.h: путь ghoul2/DFO -> renderInfo.modelName -> NPC_type), без усечения 32 байт. Покрыто ctest cinematic_skip_test.
