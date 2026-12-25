---
id: "HUB-01"
title: "Интеграция бонусного Virtual Voyager (tour/deck01..15 + _holodeck_*) в Сезон 1"
status: completed
effort: l
tags: ["hub", "геймплей"]
phase: "m07-geo-pass"
completed_at: 2026-12-25
---

## Задача
Интеграция бонусного Virtual Voyager (tour/deck01..15 + _holodeck_*) в Сезон 1 как полноценного исследуемого корабля-хаба между эпизодами по аналогии с USS Enterprise-E
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 25.12: «и еще одно отступление от скоупа: я бы хотел интегрировать бонус-вояджер в игру таким же хабом, как энтерпрайз-e во второй части»

## Заметки
- 25.12: Интегрирован бонусный Virtual Voyager (tour/deck01..15 + 8 голопалуб _holodeck_*) в Сезон 1 как полноценный корабль-хаб по аналогии с USS Enterprise-E: создан единый чисто векторный LCARS-пульт турболифта (src/ui/rml/rml_turbolift.h, assets/rml/turbolift.rml, команда turbolift, кнопка Ship Turbolift в ingame.rml), авто-трекинг прогресса Сезона 1 (ef1_hub_episode) с кнопкой MISSION DISPATCH прямо в турболифте, и перевод NPC экипажа EF1 на канонические Voyager-модели EF2 (*-voyager.tik). Проверено: turbolift_test (23/23 ASan), 142/142 ctest, перемиграция 10/10 палуб Virtual Voyager, 4 живых Vulkan-кадра (0 ошибок RmlUi, 0 утечек Vulkan).
