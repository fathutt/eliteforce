---
id: "PHY-11"
title: "Завендорить Jolt (MIT) и сделать каркас src/physics/PhysicsWorld"
status: completed
effort: s
tags: ["phy", "физика"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Завендорить JoltPhysics (MIT) в third_party/ + CMake и создать минимальный каркас src/physics/PhysicsWorld с юнит-тестом в ctest
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** third_party/, CMakeLists.txt, src/physics/, tests/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «5. рэгдолл - косметикой, PHY-05 режем до декоративных пропов/обломков»): срез 1/3 интеграции Jolt (перед PHY-07 и PHY-04).
- 17.12: Завендорен JoltPhysics v5.7.0 (MIT) в third_party/jolt/ (без Hair/GPU compute/Samples/UnitTests) и реализован независимый от движка Pimpl-фасад df3::physics::PhysicsWorld в src/physics/ с ASan/UBSan ctest physics_world_test.
