---
id: "VID-03"
title: "Живые настройки, которым не нужно ничего"
status: completed
effort: s
tags: ["vid", "движок"]
---

## Задача
Живые настройки, которым не нужно ничего: пять читаются каждый кадр
- **Блокер:** VID-01
- **Источник:** находка 27.08
- **Файл:** code/rd-vulkan/tr_init.cpp

## Заметки
- НАЙДЕНО 27.08 при разборе VID-01. r_surfaceSprites (vk_shade_geometry, tr_cmds, tr_world), r_refraction (vk_shade_geometry, tr_backend), r_skyCubemap (tr_sky, vk_shade_geometry), r_softParticles и r_normalMapping (vk_init + таблица настроек) читаются в кадре или на пути кадра, а помечены CVAR_LATCH. То есть игроку говорят "перезапусти видео", после чего значение и так уже применилось бы. Проверять по одному: у части из них латч может держать не чтение, а ветку в создании конвейера. И r_allowExtensions - ноль чтений во всём дереве, кандидат на удаление, а не на уровень.
- СВЕРКА 13.09 по дереву 0c8fbe0: ЧАСТИЧНО. Три из пяти расшатчены: tr_init.cpp:1603 r_surfaceSprites без LATCH (+ комментарий :1598 «NOT LATCHED, AND IT NEVER NEEDED TO BE»), :1671 r_softParticles, :1963 r_refraction. Остался один: tr_init.cpp:1595 r_skyCubemap с CVAR_ARCHIVE_ND | CVAR_LATCH. r_normalMapping из списка удалён вовсе (vk_init.cpp:1432 «r_normalMapping and r_specularMapping were archived, latched settings with»), r_allowExtensions — 0 совпадений.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «сделана по факту», уверенность высокая. ОСНОВАНИЕ: Все пять разобраны: r_surfaceSprites (VID-11), r_softParticles и r_refraction (VID-05) расшатчены, r_normalMapping удалён, r_allowExtensions удалён (VID-10); оставшийся r_skyCubemap латчен по делу — VID-11: читается при разборе неба, место на ступени MATERIALS, которая снята (VID-12). ПРАВКА: сделано; r_skyCubemap остаётся латченым (VID-11/VID-12).
