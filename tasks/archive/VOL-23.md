---
id: "VOL-23"
title: "Плёнка на воде светится, как подсвеченная изнутри"
status: completed
effort: s
tags: ["vol", "рендер"]
phase: "4 Рендер"
completed_at: 2026-12-07
---

## Задача
Плёнка на воде светится, как подсвеченная изнутри
- **Источник:** заявка 25.08
- **Файл:** code/rd-vulkan/shaders/glsl/liquid_frag.tmpl
- **Источник кода:** ПРОВЕРЕНО: нет. Наша работа

## Заметки
- ЗАЯВКА: 'плёнка на воде светится, как голограмма... как будто подсвечена изнутри, а не сверху'. УТОЧНЕНО ЗАЯВИТЕЛЕМ: подсветка была С САМОГО НАЧАЛА, до изменений 24-25 августа. Значит это НЕ регрессия отражений, и три кадра с r_liquidSsr/r_liquidSkyReflect её не объяснят. Кандидат по коду остаётся тот же и теперь он старше отражений: liquid_frag.tmpl, out_color.rgb = mix( body, sky, fresnel ) + sky * spec - блик СЛОЖЕН поверх, а не подчинён френелю. Аддитивный член на полупрозрачной поверхности читается как внутреннее свечение, и он был там и с константным небом. Правильная форма: блик - тоже отражение, значит не может быть ярче отражения, которому принадлежит.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/liquid_frag.tmpl:672 `out_color.rgb = mix( body, sky, fresnel ) + sky * spec;` (блик по-прежнему СЛОЖЕН поверх, а не подчинён френелю; :308 `float fresnel = 0.02 + 0.98 * pow( 1.0 - NV, 5.0 );`, :315 `float spec = pow( NH, max( u_global.liquidLight.w, 1.0 ) );`)
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Механизм назван и жив (сверка 27.08: liquid_frag.tmpl:672 «mix(body, sky, fresnel) + sky * spec» — блик сложен поверх, а не подчинён френелю), но блокер «скриншоты» — проверка картинкой (BENCH-PIC-01), ФАЙЛ со старым путём. ПРАВКА: открыто: «Блик воды подчинить френелю: блик — часть отражения и не ярче его (assets/shaders/glsl/liquid_frag.tmpl, строка out_color); приёмка — глазами владельца»; блокер «скриншоты» снять; VOL-24 влить сюда.
- 07.12: forced alpha-composite blend (SRC_ALPHA/ONE_MINUS_SRC_ALPHA, no depth write) on TYPE_LIQUID eliminating additive hologram glow, outdoor sun glint via tr.sunLight; verified on yavin1b live + all smokewater* lanes + smokereference PASS, commit 512c73cf
