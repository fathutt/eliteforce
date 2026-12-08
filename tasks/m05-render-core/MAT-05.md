---
id: "MAT-05"
title: "Загружать .dfm напрямую в MaterialDef без ToShaderBody и CPU-репака"
status: pending
effort: m
tags: ["mat", "материалы"]
phase: "m05-render-core"
---

## Задача
Реализовать прямой загрузчик .dfm в MaterialDef с единой линейной ORM-раскладкой, убрав транспилятор ToShaderBody (dfm.cpp:597) и CPU-перепаковку R_BuildSDRSpecGlossImage
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/asset/dfm.cpp, src/render/vulkan/tr_shader.cpp, src/render/vulkan/vk_image.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения MAT-04.
