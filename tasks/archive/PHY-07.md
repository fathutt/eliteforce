---
id: "PHY-07"
title: "Загрузить dfw::ColMesh (collision.glb) в JoltPhysics"
status: completed
effort: m
tags: ["phy", "физика"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Загрузить коллизию уровня dfw::ColMesh (collision.glb, выпуклые оболочки/треугольный меш) в JoltPhysics без BSP-брашей и патчей Безье
- **§:** ф9
- **Источник:** решение 19.08
- **Источник кода:** ПРОВЕРЕНО: Jolt (MIT) — выпуклые оболочки и меш-шейпы штатные

## Заметки
- Браш ПО ОПРЕДЕЛЕНИЮ выпуклое тело - конвертация почти бесплатна. Это и был довод за Jolt
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/qcommon/cm_local.h:71 `} cbrush_t;` и :129 `cbrush_t *brushes;` — браши живут только в CM_*, code/qcommon/cm_patch.cpp тесселирует патчи для трассировки. Никакой конвертации в физдвижок нет: Jolt в дереве отсутствует.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность высокая. ОСНОВАНИЕ: Jolt нет, браши живут только в CM_* (сверка 27.08). Дублей и противоречий с библией нет. Старые пути только в датированной сверке (сейчас src/core/cm_*).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»): вход — чистая collision.glb (ColMesh/convex hulls), без BSP-брашей и патчей Безье.
- 08.12: добавлен явный блокер PHY-11 (вендоринг Jolt и PhysicsWorld) и актуализирован заголовок под dfw::ColMesh.
- 17.12: Реализован быстрый парсер MODL+COLL (dfw::ReadCollisionBytes/ReadCollisionFile) и загрузчик статической коллизии мира в JoltPhysics (src/physics/PhysicsColMesh.{h,cpp}) с чанкованием MeshShape без BSP и патчей Безье. Проверено на синтетике и реальных .dfw картах (academy1, yavin1, kejim, artus 434k tris, doomgiver 402k tris) под ASan/UBSan.
