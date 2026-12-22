---
id: "ENG-27"
title: "ENG-27"
status: completed
tags: ["eng"]
completed_at: 2026-12-22
---

## Задача

## Заметки
- 22.12: (1) Шов на небе: в skycube.frag и skyorbital.frag заменён float-хеш fract(p*0.1031) на битово-точный целочисленный 32-битный хеш (ivec2/ivec3), убирающий 1-ULP перехлёст под NVIDIA FMA. (2) Тени: починено отсечение кастеров в R_SetupSunCascades (SunShadowCullBounds + dl->linear=qtrue, r_sunShadowPad=2560, запись dflBakerVersion в UploadDflLighting), плюс в common/shadow.glsl 3x3 бокс PCF заменён на 16-tap повёрнутый диск Фогеля с IGN (убраны «пила» и 3 полосы-призрака). (3) Shift = спринт: убрана ходьба на Shift для игрока, добавлены BUTTON_SPRINT + bg_sprint.h + g_sprintScale=1.35, переименованы подписи на sprint (BUTTON_WALKING сохранён для NPC AI). (4) Лайв-релоад .dfo (BUG-5): добавлен FS_RefreshLooseIndices() при старте r_hotReload 1 и на devmap, поправлено сравнение слешей Windows в FS_NotifyExternalFile(), добавлен R_ForgetMissingImages() в RE_HunkClear() и RE_ReloadModelByPath(), починен матчинг resolvedVfsPath по всем gDfoModels, догрузка новых .dfm/.png, перепривязка DfoG2Instance и flush staging-буфера. Юнит-тесты sun_shadow_test + sprint_test проверены red->green, ctest 155/155, гейт 8/8 (policy release tests smoke smokejo smokeshadowmap smokesun smokeskyclouds) зелёный.
