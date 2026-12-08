---
id: "BEN-35"
title: "Течь элементов RmlUi на выходе роняет три лейна"
status: cancelled
effort: s
tags: ["ben", "стенд"]
phase: "1 Фундамент"
cancelled_at: 2026-12-08
---

## Задача
Течь элементов RmlUi на выходе роняет три лейна
- **Источник:** находка 26.08
- **Файл:** src/ui/rml/cl_rml.cpp
- **Источник кода:** ПРОВЕРЕНО: нет. Наш стенд
- **Эпик: разбор:** течь RmlUi на выходе; роняет полосы -> 2 Стенд?

## Заметки
- "Element meta pool not empty on shutdown, 9-11 object(s) leaked" на выходе; падают smokeuiloc, smokermlsettings, smokejormlsettings. Кто-то держит Rml::Element живым к моменту Rml::Shutdown. К правкам Vulkan отношения не имеет, всплыло на первом полном сборе на его железе.
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: code/client/cl_rml.cpp:458-479 — CL_RmlShutdown обнуляет указатели и сразу зовёт Rml::Shutdown(), НЕ снимая контекст: code/client/cl_rml.cpp:478 rml_connect_looked = qfalse; code/client/cl_rml.cpp:479 Rml::Shutdown(); Rml::RemoveContext есть только на другом пути — code/client/cl_rml.cpp:4527 в CL_RmlRendererLost, и там же (4530-4535) чистятся rml_menu/rml_menu_closing, которых CL_RmlShutdown не трогает вовсе. Три лейна на месте: tools/ci/local.sh:1836 stage_smokeuiloc, :1979 stage_smokermlsettings, :2026 stage_smokejormlsettings.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность низкая. ОСНОВАНИЕ: Сверка 27.08: CL_RmlShutdown зовёт Rml::Shutdown без RemoveContext и не чистит rml_menu/rml_menu_closing; но в REPO-02 (21.09) эти три полосы (smokeuiloc, smokermlsettings, smokejormlsettings) в списке красных не значатся — проверить, не снята ли течь попутно (171036d7 правил соседний CL_RmlRendererLost). Путь теперь src/ui/rml/cl_rml.cpp.
- 24.09 ЖИВА, но безвредна: «Element meta pool not empty on shutdown» — 12 объектов в smokeuiloc, 9 в smokejormlsettings. Полосы зелёные, падений нет. Причина не разбиралась. Брать при следующей работе над закрытием RmlUi, не отдельно.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): влита в общую пачку RmlUi (FND-91).
