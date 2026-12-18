---
id: "CIN-15"
title: "Заменить mon_mothma*.roq на живую 3D-модель голограммы в cinematic1 (JO-02)"
status: completed
effort: m
tags: ["cin"]
phase: "m10-remaster-ja"
completed_at: 2026-12-18
---

## Задача
Заменить плоский пререндер mon_mothma*.roq в cinematic1 (JO) на живую 3D-модель с голограммным шейдером в движке. Все остальные .roq в JO (10 шт.) и JA (14 шт.) остаются видеофайлами.
- **Источник:** screenplay-to-engine-tasks.md (17.12, P0 #4)
- **Файл:** data/jo/scripts/ (cinematic1), src/render/vulkan/

## Заметки
- 18.12: добавлен голограммный шейдер RF_HOLOGRAM в Vulkan (gen_frag.tmpl + vk_shade_geometry.cpp + tr_main.cpp: сканлайны, полоса интерференции, мерцание, 3D Fresnel-рим), PW_HOLOGRAM + SET_HOLOGRAM/SET_SPAWN_NPC в Q3_Interface; cinematic1 переведён с плоских mon_mothma*.roq на живую 3D-голограмму MonMothma.
