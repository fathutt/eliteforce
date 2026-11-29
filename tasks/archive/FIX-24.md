---
id: "FIX-24"
title: "Vertex attribute at location 0 not consumed by vertex shader"
status: completed
effort: s
tags: ["fix", "рендер"]
---

## Задача
Vertex attribute at location 0 not consumed by vertex shader
- **Источник:** находка 26.08
- **Файл:** code/rd-vulkan/vk_pipelines.cpp, vk_shade_geometry.cpp, vk_vbo_surfacesprites.cpp, tr_local.h, shaders/glsl/surface_sprite_vert.tmpl

## Заметки
- НАЙДЕНО 26.08 на yavin1: vkCreateGraphicsPipelines жалуется на неиспользуемый входной атрибут. Не UB, но это описание вершинного ввода, которое расходится с шейдером - то есть кто-то из двух врёт.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/surface_sprite_vert.tmpl:48 «layout(location = 0) in uint in_vertex_id; // unused» против code/rd-vulkan/vk_pipelines.cpp:352-353 «vk_push_bind( 0, sizeof( uint32_t ) ); // xyz array / vk_push_attr( 0, 0, VK_FORMAT_R32_UINT );». Врёт описание ввода: атрибут location 0 объявляется в конвейере, а шейдер вход не потребляет (объявлен и не используется — компилятор выкидывает его из интерфейса). yavin1 — карта с поверхностными спрайтами (трава), то есть ровно этот конвейер.
- СДЕЛАНО 13.09: врал не шейдер, а описание ввода, и врало трижды. Угол берётся из «gl_VertexIndex & 3» (surface_sprite_vert.tmpl:116), а gl_VertexIndex в indexed indirect приходит ИЗ ИНДЕКСНОГО БУФЕРА tr.ss.ibo {0,1,2,2,3,0}. Рядом лежал вершинный буфер tr.ss.vbo из тех же четырёх чисел {0,1,2,3}, биндинг 0 со stride 4, атрибут location 0 и объявление in_vertex_id - четыре записи одного факта, ни одна из которых не читалась. Убраны все четыре: объявление в шейдере, vk_push_bind(0)/vk_push_attr(0,0), сам буфер (vk_create_surface_sprite_quad теперь создаёт только IBO, поле tr.ss.vbo удалено), а инстансный поток биндится с bind_base=1, bind_count=5 - номера 1..5 сохранены, иначе пришлось бы двигать и location в шейдере. ПРОВЕРКА: чистая сборка. Кадр ждёт стенда - нужен yavin1 (трава), там и была исходная жалоба слоя проверки.
- ПОДТВЕРЖДЕНО КАДРОМ 13.09, полоса g37 на yavin_swamp под ОТЛАДОЧНОЙ сборкой, слой проверки ВКЛЮЧЁН: единственная его строка — «validation layer VK_LAYER_KHRONOS_validation is on», жалоб НОЛЬ. Спрайты при этом живы: «max estimated sprites: 272400 actual sprites: 169350 - num surfs 11820», «surface sprite VBO 69 ms». То есть атрибут убран, а рисование не изменилось.
