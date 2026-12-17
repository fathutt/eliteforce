---
id: "SKY-10"
title: "Рендерить 2.5D-кольца дальних горизонтов 4K из dfw::SkyData"
status: completed
effort: m
tags: ["sky", "рендер"]
phase: "m06-fx-atmo"
completed_at: 2026-12-17
---

## Задача
Реализовать отрисовку 2.5D-колец силуэтов 4K из уже существующего dfw::SkyData::horizonLayers (Scaled Parallax, aerial perspective, Mie-ореол, emissive); 3D-skirt авторится геометрией в Blender, не процедурным генератором
- **Источник:** SKY-PROC 08.09
- **Источник кода:** ПРОВЕРЕНО: нет. Наша работа
- **Файл:** src/asset/dfw.h, src/render/vulkan/tr_sky.cpp

## Заметки
- Механизм уже есть: RDF_SKYBOXPORTAL, drawskyboxportal, tr_scene.cpp. Даёт параллакс, которого у нарисованного горизонта нет вовсе - самая заметная разница с ретейлом.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЖИВА. Механизм на месте и не использован под задачу: tr_types.h:83 RDF_SKYBOXPORTAL 8, tr_scene.cpp:498 if (fd->rdflags & RDF_SKYBOXPORTAL); далёкой геометрии горизонта в дереве нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Следует из SKY-PROC («горизонт — далёкая геометрия»); механизм RDF_SKYBOXPORTAL на месте (сверка 13.09), далёкой геометрии нет.
- ТРЕБОВАНИЕ, перенесённое 24.09 миграцией: параметры портала неба читаются один раз при загрузке из формата карты, покадрового разбора CS_SKYBOXORG нет (бывшая MIG-05).
- 01.12 (записка владельца docs/DF3/DF3-Hybrid-Biome-Horizons.md): задача переформулирована с узкого RDF_SKYBOXPORTAL на 3-эшелонный гибрид по биомам. Эшелон 0 (небо+облака+живой IBL) уже закрыт в SKY-08/SKY-11/SKY-12; здесь — Эшелон 1 (low-poly radial Terrain/Ocean Skirt с blend-зоной 20-50 м к границе уровня) и Эшелон 2 (2-3 концентрических цилиндра 4096x1024/512 с альфой, premultiplied alpha + RGB-dilation против мип-каймы, Scaled Parallax без раздувания farPlane, единая Aerial Perspective + Mie rim от солнца, затухание ground skirt, emissive для городов/баз). Конфиг биома и слоёв хранится в формате карты (SKY-09/FMT-03) и читается один раз при загрузке (без покадрового CS_SKYBOXORG); RDF_SKYBOXPORTAL остаётся только для ретейл-совместимости до RETAIL-FREE. Для TAA/темпорального SMAA кольца с parallaxFactor>0 пишут motion vectors (prevCameraPos, стык с FX-02/FX-06). Остаётся в 6-after-pilot (после yavin1b).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): отвязано от SKY-08, убран процедурный 3D-skirt; урезано до M.
- 17.12: Реализован рендеринг 2.5D-колец дальних горизонтов 4K из dfw::SkyData::horizonLayers: загрузка текстур и опционального emissive один раз при загрузке карты с сортировкой back-to-front (tr_dfw.cpp), аналитический цилиндрический проход skyhorizon.frag поверх skyfullscreen.vert на DEPTH_RANGE_ONE (Scaled Parallax без раздувания zFar, бесшовные производные textureGrad через atan-шов, aerial perspective, Mie-ореол от солнца, ground-skirt fade, HDR emissive + premultiplied alpha), pure-C++ математика tr_sky_horizon.h и юнит-тест sky_horizon_test.
