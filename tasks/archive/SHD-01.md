---
id: "SHD-01"
title: "Перевести все стёкла EF1+EF2 на физическое стекло DF3 (PBR-60 glass{}) и"
status: completed
effort: l
tags: ["shd", "рендер-/-материалы"]
phase: "m08-light-release"
completed_at: 2026-12-27
---

## Задача
Перевести все стёкла EF1+EF2 на физическое стекло DF3 (PBR-60 glass{}) и заменить щиты, телепорт и энергобарьеры на полноценные процедурные Vulkan-шейдеры (energy{} с HDR-преломлением, Френелем, гекс-сеткой и стыком по глубине)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: «ко всему этому давай еще переведем все стекло на стекло df3, а щиты, телепорт, энергобарьеры заменим на нормальные шейдеры»

## Заметки
- 26.12: Добавлен блок energy { forcefield | shield | transporter } в dfm.{h,cpp}/dfm_load.cpp/tr_shader.cpp/vk_shade_geometry.cpp и процедурные GPU-шейдеры в refraction_frag.tmpl (HDR-преломление фона + гекс-решётка + Френель + стык по scene_depth_texture + звёздные колонны транспортера); через tools/migrate/ef_upgrade_glass_energy.py переведены 119 материалов EF2+EF1 (59 стёкол на DF3 PBR-60 glass{}, 28 энергобарьеров, 28 щитов, 4 транспортера) с сохранением gameplay surface flags. Проверено: dfm_test PASS, 146/146 ctest, ef_smoke.sh PASS (MAD=20.16, 0 VUID, 0 утечек), визуальные кадры Vulkan.
