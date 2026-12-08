---
id: "BND-04"
title: "Bindless-текстуры: массивы sampler2D/samplerCube, индексы в SSBO"
status: cancelled
effort: xl
tags: ["bnd", "рендер"]
phase: "4 Рендер"
cancelled_at: 2026-12-08
---

## Задача
Bindless-текстуры: массивы sampler2D/samplerCube, индексы в SSBO — убирает наборы дескрипторов на draw (класс FIX-22/FIX-23) и оси перестановок по текстурам (BND-02)
- **§:** ф5
- **Источник:** роадмап §3.5
- **Источник кода:** ПРОВЕРЕНО: zeux/niagara (MIT) — bindless в рабочем виде. JKSunny prototype-pbr-bindless (GPLv2) отстал на 14 месяцев: читать стратегию, писать заново

## Заметки
- ВНИМАНИЕ 27.08: bindless не сделан, устарело ОБОСНОВАНИЕ. «Десять наборов на draw» и «отключается молча» больше не верны: пять PBR-картинок собраны в один push-descriptor сет (VK_DESC_COUNT 6), а движок печатает, каким путём он освещает и почему (vk_init.cpp:848-872).
- Чинит FIX-04: на maxBoundDescriptorSets < 11 весь PBR молча выключается. 10 сетов на draw -> 2
- СВЕРКА 27.08 по дереву cd9d076: ПРОТУХЛА. Пять PBR-картинок собраны в один push-descriptor сет, порог упал с 11 до VK_DESC_COUNT=6, а отключение PBR больше не молчит — оно печатается и по этой строке ориентируется tools/verify/verify.py. Сам bindless в дереве по-прежнему отсутствует (grep по "bindless" в code/ пуст), но обоснование строки (FIX-04, "10 сетов на draw", "молча") уже неверно. ДОКАЗАТЕЛЬСТВО: code/rd-vulkan/shaders/glsl/global.h:47-54 "#define VK_DESC_PBR 5 ... #define VK_DESC_COUNT 6" ("Пять сетов по одной картинке толкали счёт к десяти... те же пять картинок на VK_DESC_PBR стоят одного сета и счёт падает до шести"); code/rd-vulkan/vk_init.cpp:861-865 "JKX: lighting path = fastlight (PBR OFF): this device reports maxBoundDescriptorSets %i, and the PBR path needs %i".
- ПЕРЕНУМЕРОВАНА 24.09: была BND-01, стала BND-04. Причина: дубль ID с BND-01 (привязки клавиш, коммит 28196d1f); номер остаётся у привязок (BACKLOG-RULES п.2)
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Bindless-текстуры: массивы sampler2D/samplerCube, индексы в SSBO»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «3. снимаем»): старые мотивы (fastlight/BND-02/FIX-22) устарели, на карте 85–220 материалов — после MAT-04 хватит 1 descriptor set на материал (как в DF1/DF2). Если после детализации контента число материалов/биндингов реально станет узким местом в GPU-профиле, завести новую точечную задачу поверх MaterialDef.
