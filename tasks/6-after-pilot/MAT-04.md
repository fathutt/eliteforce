---
id: "MAT-04"
title: "Прямой загрузчик .dfm в MaterialDef без ToShaderBody и Q3-матрицы шейдеров"
status: pending
effort: l
tags: ["mat"]
phase: "4 Рендер"
---

## Задача
Прямой загрузчик .dfm в MaterialDef без ToShaderBody и Q3-матрицы шейдеров
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/asset/dfm.cpp, src/render/vulkan/tr_shader.cpp, assets/shaders/glsl/gen_frag.tmpl
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#1). Убрать понижение .dfm -> текст Q3 .shader (ToShaderBody) и 758-модульную матрицу gen_frag.tmpl; ввести прямой MaterialDef + чистый PBR-пайплайн и 1 каноническую линейную раскладку ORM без синхронной CPU-перепаковки (vk_image.cpp:3387). Снос tr_shader.cpp — после PIL-03.
