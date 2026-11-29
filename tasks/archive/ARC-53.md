---
id: "ARC-53"
title: "Свести cg_snapshot по форме Академии (nextState указателем, DEC-01), но"
status: cancelled
effort: l
tags: ["arc", "архитектура"]
phase: "1 Фундамент"
cancelled_at: 2026-11-30
---

## Задача
Свести cg_snapshot по форме Академии (nextState указателем, DEC-01), но CG_RestartLevel оставить с CG_Init_CGents, не memset — у centity_t stl-векторы ghoul2
- **Источник:** находка 14.09
- **Файл:** src/game/{ja,jo}/cgame/cg_snapshot.cpp
- **Эпик: разбор:** две игры - один код

## Заметки
- ВОПРОС ВЛАДЕЛЬЦУ, но по существу отдельная задача, а не строка ARC-03. ПЕРВОЕ: у Академии cent->nextState это entityState_t*, CG_SetEntityNextState присваивает указатель, а CG_TransitionEntity разыменовывает с проверкой на ноль. У Изгоя это значение и копируется целиком. Разница в структуре centity_t, значит задевает всё, что её трогает. ВТОРОЕ, и это НЕ косметика: CG_RestartLevel у Академии делает memset(cg_entities, 0, sizeof(cg_entities)), а у Изгоя на этом месте CG_Init_CGents() и комментарий Рэйвена "this is a No-No now we have stl vector classes in here". В нашем дереве ghoul2 держит stl-векторы, так что академическая версия выглядит ОПАСНОЙ и брать её нельзя без отдельного разбора. ТРЕТЬЕ, мелочи: Академия не сбрасывает cent->trailTime, пропускает CG_CheckEvents для сущности 0 и сняла условие cg_timescale >= 1.0f вокруг CG_TransitionPlayerState.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив (в списке открытых находок Where-We-Are), но ФАЙЛ games/{ja,jo}/cgame старый, а «вопрос владельцу» снят правилом DEC-01 (форма Академии по умолчанию) — кроме memset по cg_entities, который опасен при stl-векторах ghoul2. ПРАВКА: открыто; ФАЙЛ: src/game/{ja,jo}/cgame/cg_snapshot.cpp; задача: «Свести cg_snapshot по форме Академии (nextState указателем, DEC-01), но CG_RestartLevel оставить с CG_Init_CGents, не memset — у centity_t stl-векторы ghoul2».
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «cg_snapshot: centity_t::nextState у Академии УКАЗАТЕЛЬ, у Изгоя ЗНАЧЕНИЕ»
- ФАЙЛ 24.09 по ревью 23.09: было «games/{ja,jo}/cgame/cg_snapshot.cpp»
- 30.11 (REG-CLEAN, MERGE -> ARC-86): сведение centity_t::nextState неотделимо от cg_local.h в ARC-86 (и снимает цикл с ARC-03). СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
