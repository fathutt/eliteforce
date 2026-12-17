---
id: "MAP-01"
title: "Генерировать 2D-схему этажей уровня офлайн из NAV-01/ColMesh"
status: completed
effort: m
tags: ["map", "ui"]
phase: "m08-ui-video"
completed_at: 2026-12-18
---

## Задача
Офлайн-генерация 2D-схемы этажей уровня из полигонов навмеша (NAV-01) / dfw::ColMesh в ассет уровня; старая развилка Level-Map.md (ортокамера/BSP/r_cullRoofFaces) закрыта
- **Источник:** запрос 03.09
- **Файл:** tools/convert/, src/asset/
- **Источник кода:** ИСТОЧНИК — ПРЕДОК ЖАНРА 08.09: карта уровня это АВТОМАП, и канонический прототип — Doom; реализации живут в GPLv2-портах. Задача сводится к проекции BSP в 2D и отбору стен, а не к рисованию интерфейса
- **Эпик: разбор:** карта уровня в датападе

## Заметки
- ЗАПРОС 03.09: показ карты уровня в UI. РАЗВЕДКА СДЕЛАНА, путь не выбран - см. JKX-Level-Map.md. В рендерере лежит целый автомап от Raven и он мёртв пятью способами: RDF_AUTOMAP не определён нигде (бит 2 в tr_types.h свободен), R_DrawWireframeAutomap выпотрошен (// TEMP и return, tr_world.cpp:1376), R_InitializeWireframeAutomap и R_AutomapElevationAdjustment не вызываются ниоткуда, _ALT_AUTOMAP_METHOD не определён, r_autoMapDisable по умолчанию 1. Плюс дыра: извлечение каркаса обрабатывает только SF_FACE, а SF_TRIANGLES и SF_GRID просто return - в JKA много патчей, карта выйдет дырявой. ЧТО РАБОТАЕТ: r_cullRoofFaces (tr_world.cpp:151) снимает крыши трассировкой вверх; ортокамера есть ровно одна - каскады теней солнца (tr_sun_shadow.h SunShadowOrtho); рендер из произвольной камеры в закадровую цель есть - R_RenderCubemapSide (tr_bsp.cpp:3873); Draw2DGeometry (tr_public.h:122) даёт произвольные треугольники с цветом на вершину; MSDF-текст отдаётся геометрией. ЧЕГО НЕТ: ортографической ветки в R_SetupProjection, обычной цветовой закадровой цели (viewParms_t целится только в грань кубмапы), примитива линии вообще, рантайм-SVG; Draw2DGeometry/CreateRawImage/Get2DSpace не выведены в syscall-таблицу cgame (в RmlUi уже есть). КУДА СТАВИТЬ: датапад, пятая вкладка - строка в CL_RmlBuildDatapad и div; шаблон 3D-в-UI готов - JkxModelElement (cl_rml.cpp:840). МАРКЕРЫ: cgame читает g_entities напрямую в SP, плюс ретейловый граф путевых точек (g_navigator.h GetNodePosition) в обеих играх. ПОЛЬЗОВАТЕЛЬ 03.09: 'надо искать середину между слишком примитивно и слишком хорошо'. Три кандидата на середину перечислены в конце документа; наклон - схема из графа путевых точек через Draw2DGeometry, она не трогает рендерер вообще.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. Все пять смертей автомапа на месте: RDF_AUTOMAP не определён; tr_world.cpp:1376 R_DrawWireframeAutomap с // TEMP; tr_init.cpp:1581 r_autoMapDisable "1"; tr_world.cpp:151 if (r_cullRoofFaces->integer).
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив (автомап Raven мёртв, src/render/vulkan/tr_world.cpp), но наклон решения — схема из ретейлового графа путевых точек (g_navigator.h), а NAV-01 заменяет .nav на Recast целиком (Where-We-Are: «не сводить то, что и так будет выброшено»); автомап Raven — «начало» по CUT-CONTENT; путь не выбран, XL без разбивки, ФАЙЛ со старыми путями. ПРАВКА: «Карта уровня в датападе: выбрать путь из трёх кандидатов разбора; маркеры и схема — от навмеша NAV-01, не от ретейлового .nav; автомап Raven — в опись (CUT-CONTENT), не в снос»; ФАЙЛ: src/render/vulkan/tr_world.cpp, src/ui/rml/cl_rml.cpp, assets/rml/datapad.rml, src/game/{ja,jo}/game/g_navigator.h.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Карта уровня в датападе»
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/tr_world.cpp, code/client/cl_rml.cpp, assets/rml/datapad.rml, games/*/game/g_navigator.h»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «6. да»): устаревшая развилка из трёх кандидатов закрыта; вкладка в датапад RmlUi вынесена в MAP-04 (S).
- 18.12: 1a1b073e: added standalone .dfmap v1 format (src/asset/dfmap.{h,cpp}) and df3convert floorplan generator from NAV-01 Detour navmesh / ColMesh; built 45/45 JA/JO .dfmap assets; covered by dfmap_test.
