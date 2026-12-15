---
id: "PBR-60"
title: "Сделать физичное стекло и преломление в .dfm (normal, Fresnel, IBL, HDR)"
status: completed
effort: m
tags: ["pbr"]
completed_at: 2026-12-15
---

## Задача
Сделать физичное стекло и преломление в .dfm (normal, Fresnel, IBL, HDR)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 15.12: «по визуалу надо дотянуть игру до условного mass effect 1 legendary edition, не до уровня современных ААА... пока что план по остальным фазам ставим на паузу, все силы бросаем на этот новый вертикальный срез»
- **Файл:** src/render/vulkan/tr_shader.cpp, assets/shaders/glsl/refraction.tmpl, assets/shaders/glsl/refraction_frag.tmpl
- **Источник кода:** ours

## Заметки
- 15.12: новый вертикальный срез Корусант (ориентир ME1 LE). В движке уже есть half-res scene copy + mip-chain + refraction_frag.tmpl, но useDistortion прибит к internal_distortion; добавить ключевое слово glass/refract в .dfm (ior, tint, normal, orm) и доработать шейдер (per-pixel normal perturbation, Schlick Fresnel, отражение IBL/скайбокса, размытие по roughness-мипам, HDR без clamp 0..1) для панорамного окна, дверей/ограждения балкона и кристалла Кайла.
- 15.12: физическое стекло в .dfm (GlassParams + ExtractGlassParams) + full-res HDR refraction_extract (vk.color_format) + normal-map perturbation, Schlick Fresnel, IBL reflection, GGX sun specular, Beer-Lambert tint в refraction_frag.tmpl. Red-first тест dfm_test, живая проверка Coruscant под VK_LAYER_KHRONOS_validation (0 VUID), gate policy+release+tests+smokereference+smoketransparency+smokejo+smoke PASS, commit 11c65c2b.
