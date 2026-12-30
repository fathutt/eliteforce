---
id: "ANIM-04"
title: "Гибридный Full Body Awareness"
status: completed
effort: m
tags: ["anim", "анимации-/-камера"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Гибридный Full Body Awareness (cg_firstPersonBody 1: видимые ноги/таз/торс игрока с ANIM-03 Foot IK, turn-in-place, динамическим сдвигом по pitch, поддержкой ZEROG-02 ходьбы по стенам/потолку, скрытием головы/рук/аттачей для камеры и честной полной тенью RF_THIRD_PERSON|RF_SHADOW_ONLY) + процедурная 1st-person анимация левой руки при взаимодействии с интерактивными предметами (cg_firstPersonInteractAnim 1, контекстные жесты по FocusInteractKind, увод viewmodel и локальная отдача камеры)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «берем вариант 1 и пилим. заодно можно предусмотреть анимацию рук при взаимодействиии с интерактивными предметами.»

## Заметки
- 30.12: Реализованы гибридный Full Body Awareness (cg_firstPersonBody 1) и процедурная 1st-person анимация левой руки при взаимодействии с интерактивными предметами (cg_firstPersonInteractAnim 1): (1) src/game/cgame/cg_firstperson_body.h — FirstPersonBodyController (turn-in-place с порогом 52°, динамический сдвиг назад 10.5u -> 4.5u при взгляде вниз, честный ортонормированный базис ZEROG-02 по magNormal вплоть до 180°-потолка без NaN) и FirstPersonInteractController (4 контекстных жеста PanelTap/GrabPickup/RepairHold/PushLever по FocusInteractKind, увод viewmodel вправо-вниз и тактильный микро-кивок камеры); (2) src/server/hz_anim_runtime.h + hz_asset_bridge.cpp + cg_anim.{h,cpp} — AnimRuntime_MaskSkinMatrices с древовидной классификацией костей (FirstPersonBodyOnly, FirstPersonBodyWithLeftArm, FirstPersonLeftArmOnly); (3) src/server/hz_server.{h,cpp} — детектор фронта +use (lastInteractSeq/lastInteractKind в PlayerSnapshot); (4) src/game/cgame/cg_main.cpp — двойной сабмит (целый скелет в RF_THIRD_PERSON|RF_SHADOW_ONLY для полной тени и зеркал + видимый торс/ноги RF_FIRST_PERSON|RF_NOSHADOW + 2-костная левая рука SolveTwoBoneArmIK в RF_FIRST_PERSON|RF_DEPTHHACK|RF_NOSHADOW + скрытие аттачей головы от глаз с сохранением тени); (5) tests/anim04_fba_test.cpp (32/32 PASS).
