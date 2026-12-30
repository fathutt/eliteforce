---
id: "INT-01"
title: "Волна 3B — интерактивные палубы Selaco-уровня и системные режимы тревоги корабля"
status: completed
effort: l
tags: ["int", "корабль-/-интерактив"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна 3B — интерактивные палубы Selaco-уровня и системные режимы тревоги корабля внутри ShipDeckGraph/FocusInteractable/ANIM-04: оперативные LCARS-консоли (силовые поля в проёмах, свет, гравитация), рабочие репликаторы с анимацией руки, простреливаемые крио-трубы (тушение + мгновенное охлаждение фазера) и плазменные катушки с ЭМИ-дугой, а также полноценные системные режимы корабля Normal / Yellow Alert / Red Alert / Blue Alert / Blackout (влияние на EPS, щиты, O2/EVA, свет, зрение ИИ, силовые поля, AmbientCrew и ручное переключение с LCARS-терминалов)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «все подтверждаю. и еще, не помню, была ли такая идея: сделать различные режимы для корабля - красная тревога, желтая тревога итд»

## Заметки
- 30.12: Системные режимы тревоги корабля (Normal/Yellow/Red/BlueAlert/Blackout с игровыми модификаторами зрения ИИ, EPS, щитов, O2/EVA, авто-силовых полей, репликаторов + сапфирово-бирюзовый маяк BlueAlert=4 в tr_pbr_specialty.h/tr_scene.cpp) и интерактивные узлы палубы в стиле Selaco (LcarsForcefield, LcarsLighting, LcarsGravity, LcarsAlertTerminal, Replicator, разрушаемые CryoPipe и PlasmaCoil) интегрированы в ShipDeckGraph, EpsGridManager, FocusInteractableManager, campaign_mechanics.cpp, hz_server.cpp и cg_main.cpp. Верификация: int01_ship_interact_test 305/305 PASS, ctest 174/174 PASS, live Vulkan r_validation=1 EF2+EF1 VUID=0/0 утечек.
