---
id: "MAT-04"
title: "Заменить матрицу gen_frag.tmpl и shaders.json чистым PBR-шейдером"
status: completed
effort: m
tags: ["mat"]
phase: "m05-render-core"
completed_at: 2026-12-16
---

## Задача
Перевести рендер на чистый PBR-шейдер поверх MaterialDef (MAT-05), убрав матрицу gen_frag.tmpl и мёртвые оси ghoul2_/mdv_ из shaders.json (снос tr_shader.cpp после PIL-03)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 07.12 (ревью ретейл-якорей, вариант 1)
- **Файл:** src/asset/dfm.cpp, src/render/vulkan/tr_shader.cpp, assets/shaders/glsl/gen_frag.tmpl
- **Источник кода:** ours

## Заметки
- 07.12: ревью ретейл-якорей (#1). Убрать понижение .dfm -> текст Q3 .shader (ToShaderBody) и 758-модульную матрицу gen_frag.tmpl; ввести прямой MaterialDef + чистый PBR-пайплайн и 1 каноническую линейную раскладку ORM без синхронной CPU-перепаковки (vk_image.cpp:3387). Снос tr_shader.cpp — после PIL-03.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на MAT-05 (M, прямой MaterialDef) -> MAT-04 (M, чистый PBR-шейдер).
- 16.12: чистый единый metallic-roughness ORM PBR-путь в gen_frag.tmpl и refraction_frag.tmpl (убран constant_id=11 physical_texture_set и ветка spec-gloss, убран мёртвый блок rend2). Срезана матрица shaders.json с 406 (исходно 758) до 160 SPIR-V модулей (слоты 370 -> 124): удалена ось env (USE_ENV / 21 TYPE_*_ENV / ApplyEnvironmentMapping), удалён 3-текстурный коллапс tx2/USE_CL2/mtEnv3, переименованы оси ghoul2_/mdv_ -> skinned_/static_ (USE_VBO_SKINNED/USE_VBO_STATIC), добавлены program-level when-гарды отсекающие невалидные lightmap-комбинации.
