---
id: "FIX-39"
title: "shade_buffers биндятся с нуля, а смещения - с bind_base"
status: completed
effort: s
tags: ["fix", "рендер"]
phase: "1 Фундамент"
completed_at: 2026-12-07
---

## Задача
shade_buffers биндятся с нуля, а смещения - с bind_base
- **Источник:** находка 13.09 (по ходу FIX-24)
- **Файл:** src/render/vulkan/tr_backend.cpp
- **Эпик: разбор:** ошибка привязки буферов

## Заметки
- НАЙДЕНО 13.09. tr_backend.cpp:1160-1163 зовёт vkCmdBindVertexBuffers( ..., drawItem.bind_base, drawItem.bind_count, drawItem.shade_buffers, drawItem.shade_offset + drawItem.bind_base ) - массив буферов берётся С НУЛЯ, а массив смещений со СДВИГОМ на bind_base. Сегодня это безвредно только потому, что в каждом пути все элементы shade_bufs - один и тот же VkBuffer (мировой VBO, модельный VBO, вершинный буфер кадра). Единственное место, где элемент отличался, был shade_bufs[0] = tr.ss.vbo у поверхностных спрайтов, и там bind_base был 0, так что не совпало. FIX-24 убрал и это. То есть проверки нет: первый же путь, где буферы разные и bind_base не ноль, свяжет чужой буфер с чужим смещением молча. Решение - либо shade_buffers + bind_base в бэкенде (сегодня это no-op везде), либо смещения тоже с нуля. Проверяется мутацией: положить в shade_bufs[0] заведомо другой буфер на пути с bind_base>0.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: Дефект жив и перечислен открытым в DF3-Where-We-Are («shade_buffers и смещения индексируются по-разному»); коммит bdda20cd (FIX-24) его только вскрыл. Дефект формулировки — колонка Файл со старым путём. ПРАВКА: Формулировка без изменений; Файл: src/render/vulkan/tr_backend.cpp. Проверка мутацией (как в строке) остаётся.
- ФАЙЛ 24.09 по ревью 23.09: было «code/rd-vulkan/tr_backend.cpp»
- 07.12: 3aeebe6b: shade_buffers индексируется с bind_base (+ DF3_VertexBindSlice) в обоих местах (tr_backend.cpp и vk_shade_geometry.cpp), покрыто vk_draw_state_test.
