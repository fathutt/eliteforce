---
id: "PBR-13"
title: "Гипотеза: PBR лепит глянец на каждую ретейловую текстуру"
status: cancelled
effort: m
tags: ["pbr", "рендер"]
---

## Задача
Гипотеза: PBR лепит глянец на каждую ретейловую текстуру
- **Блокер:** PBR-11
- **Источник:** заявка 25.08
- **Файл:** code/rd-vulkan/tr_shader.cpp:5339

## Заметки
- СНЯТО 27.08 по прямому ответу пользователя: «глянца на каждой поверхности нет, эту задачу можешь снять». Гипотеза не подтвердилась глазами на железе.
- ВОЗВРАЩЕНО В РАБОТУ 25.08. Сначала снято заявителем ('глянца нет'), потом его же скриншот показал в консоли строку 'normal maps: generated 10 from albedo' - то есть r_genNormalMaps У НЕГО ВКЛЮЧЁН. Он CVAR_ARCHIVE | CVAR_LATCH, по умолчанию 0, значит остался в конфиге с какого-то прошлого включения. Что делает: выводит нормаль ИЗ ЦВЕТА для каждой поверхности (нарисованный узор становится рельефом), и tr_shader.cpp:5343 следом навешивает физическую карту и PBR_HAS_PHYSICALMAP. Глянца это может и не давать, но лепит выдуманный рельеф на десять ретейловых текстур сразу. Проверка: set r_genNormalMaps 0 + vid_restart. Отдельный вопрос к нам: стоит ли включённому по архиву latch-cvar-у так тихо менять всю картинку - как минимум движок должен говорить это громче одной строки в потоке загрузки.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_shader.cpp:5339 `if ( !pStage->normalMap && r_genNormalMaps->integer )` / :5340 `vk_add_compute_normalmap( pStage, albedo, flags );`; :5343 `if ( pStage->normalMap && !pStage->physicalMap )` ... :5351 `pStage->vk_pbr_flags |= PBR_HAS_PHYSICALMAP;`; code/rd-vulkan/tr_init.cpp:1630 `{ &r_genNormalMaps, "r_genNormalMaps", "0", CVAR_ARCHIVE | CVAR_LATCH,`; громкость по-прежнему одна строка: code/rd-vulkan/vk_normalmap.cpp:339 `CL_RefPrintf( PRINT_ALL, "normal maps: generated %d from albedo\n",`
