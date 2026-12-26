---
id: "ART-01"
title: "Визуальный язык и авторинг текстур в духе бумер-шутера по образцу DF3 §6"
status: completed
effort: l
tags: ["art", "визуал"]
phase: "m08-light-release"
completed_at: 2026-12-27
---

## Задача
Визуальный язык и авторинг текстур в духе бумер-шутера по образцу DF3 §6 (NEAREST_MIPMAP_NEAREST + 16x aniso для albedo/ORM/emissive, LINEAR_MIPMAP_LINEAR + 16x для normal maps, 128-256 текс/м без ИИ-мыла, EF-Visual-Language.md под биомы Star Trek и PBR-авторинг)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 26.12: «и наверное будем авторить текстуры и выстраивать подход к визуалу в духе бумер-шутера (для точных примеров смотри последние дизайн доки df3)»

## Заметки
- 26.12: Написан docs/EF-Visual-Language.md (палитры всех 10 биомов Star Trek, плотность 128-256 / 256-384 текс/м, правила фильтрации); дефолт Vulkan r_textureMode переведён на GL_NEAREST_MIPMAP_NEAREST + 16x анизотропия для albedo/ORM/emissive и IMGFLAG_SMOOTH_FILTER (GL_LINEAR_MIPMAP_LINEAR + 16x) для normal maps/water normals + vk_sampler_policy.h + vk_sampler_policy_test (19/19); добавлен tools/texgen/ef_boomer_tex.py. Проверено в живом Vulkan (Enterprise-E, Starfleet Academy, Borg Sphere, Drull, Voyager) и 146/146 ctest.
