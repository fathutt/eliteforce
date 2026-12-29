---
id: "ARCH-02"
title: "Консолидация Столпов 3-6 Hazard Engine без разрозненных швов"
status: completed
effort: xl
tags: ["arch", "архитектура-движка"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Консолидация Столпов 3-6 Hazard Engine без разрозненных швов: (3) ShipDeckGraph + ShipCrisisDirector — единый граф состояния секторов корабля (EPS питание, целостность, давление/вакуум, гравитация, r_deckAlert, взрывы консолей/screenLights, OpenAL EFX, air_particles) и умный L4D/FTL-директор процедурных кризисов в боевых фазах (crisis_mode siege/derelict/off, кривая напряжения с паузами, честный телеграф 1.2-2 с, процедурный выбор пробоин/гравитации/EPS через PCG32, реактивные абордажные обходы и высадки транспортером, защита CRISIS_EXEMPT и автопауза в SCRIPTED); (4) CombatHitPipeline — типизированный DamageImpulse + декларативная матрица отклика материалов (.dfscript) для щитов Боргов/прожогов/консолей/стекла PBR-60/маскировки/0g-импульсов Jolt без строковых эвристик; (5) FocusInteractable — единый компонент интерактива Триады (Фазер/Трикодер/PADD + одна контекстная кнопка F) и единый поток 3D-маркеров правого визора UI-04; (6) CharacterPoseStack — строгий детерминированный стек позы персонажа (клипы -> ACT-01 -> Foot/Hand IK -> Gaze/FACS -> пружины/рэгдолл -> скин/ожоги)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 29.12: «прогулки по стенам и потолку заводим под вторую волну»; «по ИИ, навигации, rage и dfscript: я бы делал это не разрозненными подсистемами с прикрученными сбоку фичами, а какой-то единой органичной системой»; «отлично, все берем»

## Заметки
- 29.12: Волнa 2A (commit bde8601a): консолидированы столпы 3-6 — ShipDeckGraph + L4D/FTL ShipCrisisDirector (crisis_mode, PCG32, телеграф 1.2-2.0s, CRISIS_EXEMPT, пауза при SCRIPTED), CombatHitPipeline + .dfscript MaterialResponseTable, FocusInteractableManager (единый поток видов 1..15 в визор UI-04 при 394/394 потолке api/hud.h), CharacterPoseStack в hz_anim_runtime.cpp. Тест arch02_pillars_test (ASan) + 168/168 ctest + ef_smoke.sh PASS.
