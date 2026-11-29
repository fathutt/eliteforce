---
id: "PHY-04"
title: "Jolt: рэгдолл на нашем скелете (.dfo, MDL-05/06) через Ragdoll/SkeletonPose"
status: pending
effort: xl
tags: ["phy", "физика"]
dependencies: ["PHY-07"]
phase: "7 Геймплей"
---

## Задача
Jolt: рэгдолл на нашем скелете (.dfo, MDL-05/06) через Ragdoll/SkeletonPose, вместо broadsword
- **§:** ф9
- **Блокер:** PHY-06,PHY-07
- **Источник:** решение 19.08
- **Источник кода:** ПРОВЕРЕНО: Jolt (MIT) — уже выбран

## Заметки
- Библиотека выбрана: MIT, рэгдолл первого класса. Сначала JOB-03 - без расшивки статик переносить нечего
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: в third_party/ лежат только dr_libs, gsl-lite, libjpeg-turbo, libpng, minizip, stb, vma, volk, zlib - Jolt не подключён (grep по "jolt" по code/, games/, CMakeLists.txt пуст); рэгдолл остаётся старый broadsword'овский - code/rd-vulkan/tr_init.cpp:1690 "{ &broadsword, \"broadsword\", \"0\", CVAR_ARCHIVE_ND, \"the ragdoll system, off by default...\" }".
- 08.09 ПЕРЕОЦЕНКА — ПОВЫСИТЬ: Скелет теперь наш — препятствие снято. Побочно закрывает ANI-06 как класс: смерть перестаёт быть клипом.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность высокая. ОСНОВАНИЕ: «Рэгдоллы Ghoul2» противоречат RETAIL-FREE/MDL-05: Ghoul2 изымается (~19 000 строк). JOB-03, названная в заметке первым шагом, снята. Блокер PHY-06 фактически закрыт (SAV-13). ПРАВКА: Новая формулировка: «Jolt: рэгдолл на нашем скелете (.dfo, MDL-05/06) через Ragdoll/SkeletonPose, вместо broadsword». Блокеры: PHY-07, MDL-05 (PHY-06 и JOB-03 снять). Пути в заметке → src/render/vulkan/tr_init.cpp.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «▲ Jolt: рэгдоллы Ghoul2 на Ragdoll/SkeletonPose»
