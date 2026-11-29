---
id: "WLD-04"
title: "r_mergeLeafSurfaces / r_mergeMultidraws"
status: cancelled
effort: m
tags: ["wld", "мир"]
---

## Задача
r_mergeLeafSurfaces / r_mergeMultidraws
- **§:** 48
- **Блокер:** WLD-02
- **Источник:** находка 32
- **Источник кода:** ПРОВЕРЕНО: r_mergeLeafSurfaces есть в rend2-форках SomaZ и xycaleth (GPLv2); в ioq3 mainline его нет — грепнуто 08.09

## Заметки
- Про то же самое, лицензия совместима
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Половина строки уже в дереве: multidraw-слияние для модельных поверхностей работает всегда (переключателя r_mergeMultidraws нет), для Ghoul2 оно сейчас намеренно отключено пробой FIX-26. Слияния поверхностей листьев (r_mergeLeafSurfaces) нет вовсе. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/tr_surface.cpp:2296-2302 `// merge this into any existing multidraw primitives ... //if (r_mergeMultidraws->integer)` — слияние выполняется безусловно, cvar только в комментарии; code/rd-vulkan/tr_ghoul2.cpp:3787-3788 `// TEMPORARY probe for FIX-26: no merging at all.` / `if ( 0 )`; `grep -rni "MergeLeafSurfaces" code/rd-vulkan/` — пусто
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «устарела», уверенность средняя. ОСНОВАНИЕ: Половина сделана (multidraw-слияние работает безусловно, tr_surface.cpp), а слияние поверхностей листьев — это ровно WLD-02 (кластеры + indirect); заметка сама: «Про то же самое». ПРАВКА: Состояние «снято»: multidraw сделан, r_mergeLeafSurfaces поглощена WLD-02. Пробу FIX-26 в tr_ghoul2.cpp вести в FIX-26.
