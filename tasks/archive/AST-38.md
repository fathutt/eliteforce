---
id: "AST-38"
title: "Переделать пропы и саундскейп Корусанта в .dfo + PBR (ME1 LE)"
status: completed
effort: m
tags: ["ast"]
completed_at: 2026-12-15
---

## Задача
Переделать пропы и саундскейп Корусанта в .dfo + PBR (ME1 LE)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 15.12: «по визуалу надо дотянуть игру до условного mass effect 1 legendary edition, не до уровня современных ААА... пока что план по остальным фазам ставим на паузу, все силы бросаем на этот новый вертикальный срез»
- **Файл:** data/jo/model/, data/jo/texture/coruscant_v2/, data/jo/level/src/coruscant/entities.src
- **Источник кода:** ours

## Заметки
- 15.12: новый вертикальный срез Корусант (ориентир ME1 LE). Пересобрать в Blender 5.2 (через blender_bridge build-model) ключевые пропы кабинета в mid-poly .dfo + PBR: стол Мон Мотмы (инкрустация + голопроектор), обтекаемые кресла в стиле Атаки клонов, живые растения (ветки + альфа-листья вместо угловатых крон/2002-крестов), книги/датапады/кружки, гранёный преломляющий кристалл Кайла (под PBR-60); заменить soundSet kejim_interior на аутентичный саундскейп Корусанта (кабинет + ветер/трафик на балконе + EFX room/outdoor).
- 15.12 (Wave 2 Coruscant, ME1 LE): собраны в headless Blender 5.2 и скомпилированы в .dfo 2.0 + PBR 12 mid-poly пропов Корусанта (desk_mothma, chair_diplomat, chair_mothma, crystal_{hero,desk,hand} с физичным стеклом PBR-60, plant_{office,balcony,urn} с 3D-ветками и альфа-вырезными листьями alphafunc GE128 + sss foliage, datapad_nr, cup_nr, desk_lamp_nr) + аутентичный саундскейп coruscant_office (reverb room) и coruscant_balcony (reverb outdoor) вместо kejim_interior. Проверено на RTX 3070 (7 кадров 1920x1080, 0 ошибок OpenAL/Vulkan).
