---
id: "PHY-04"
title: "Сделать клиентский косметический Jolt-рэгдолл на скелете .dfo"
status: completed
effort: l
tags: ["phy", "физика"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Привязать dfo_anim::Skeleton к JPH::Ragdoll (капсулы/лимиты в данных модели, импульс смерти, запись поз в DfoModelInstance) как чисто клиентскую косметику без участия в сейве и реплее
- **§:** ф9
- **Источник:** решение 19.08
- **Источник кода:** ПРОВЕРЕНО: Jolt (MIT) — уже выбран
- **Файл:** src/physics/, src/asset/dfo_anim.h, src/render/vulkan/tr_dfo.cpp

## Заметки
- Библиотека выбрана: MIT, рэгдолл первого класса. Сначала JOB-03 - без расшивки статик переносить нечего
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: в third_party/ лежат только dr_libs, gsl-lite, libjpeg-turbo, libpng, minizip, stb, vma, volk, zlib - Jolt не подключён (grep по "jolt" по code/, games/, CMakeLists.txt пуст); рэгдолл остаётся старый broadsword'овский - code/rd-vulkan/tr_init.cpp:1690 "{ &broadsword, \"broadsword\", \"0\", CVAR_ARCHIVE_ND, \"the ragdoll system, off by default...\" }".
- 08.09 ПЕРЕОЦЕНКА — ПОВЫСИТЬ: Скелет теперь наш — препятствие снято. Побочно закрывает ANI-06 как класс: смерть перестаёт быть клипом.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: «Рэгдоллы Ghoul2» противоречат RETAIL-FREE/MDL-05: Ghoul2 изымается (~19 000 строк). JOB-03, названная в заметке первым шагом, снята. Блокер PHY-06 фактически закрыт (SAV-13). ПРАВКА: Новая формулировка: «Jolt: рэгдолл на нашем скелете (.dfo, MDL-05/06) через Ragdoll/SkeletonPose, вместо broadsword». Блокеры: PHY-07, MDL-05 (PHY-06 и JOB-03 снять). Пути в заметке → src/render/vulkan/tr_init.cpp.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «▲ Jolt: рэгдоллы Ghoul2 на Ragdoll/SkeletonPose»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «5. рэгдолл - косметикой, PHY-05 режем до декоративных пропов/обломков»): вендоринг Jolt и PhysicsWorld вынесены в PHY-11 (S) -> PHY-07 (M, ColMesh) -> PHY-04 (L).
- 17.12: Реализован клиентский косметический Jolt-рэгдолл на .dfo скелетах (src/physics/ragdoll_system.{h,cpp}, src/client/cl_ragdoll.{h,cpp}, cvar cl_ragdoll 0/1, DFO_RagdollGetPose/ApplyPose/Clear в tr_dfo.cpp, клиентский триггер в cg_players.cpp). 11-звенная гуманоидная топология (Mixamo + Raven fallback) с капсулами, SwingTwist-лимитами, стабилизацией, импульсом смерти по точке попадания, распространением дочерних костей и вытеснением по лимиту. Исключён из серверной симуляции, сейва и реплея (+0 строк в src/engine/api/). Покрыто ctest physics_ragdoll_test.
