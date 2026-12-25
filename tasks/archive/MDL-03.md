---
id: "MDL-03"
title: "M3.2: расширить экспорт .dfscript"
status: completed
effort: l
tags: ["mdl", "модели"]
phase: "m03-fgame-ef2"
completed_at: 2026-12-25
---

## Задача
M3.2: расширить экспорт .dfscript (init/anim команды, aliascache, per-frame bounds/delta в DF3C) и реализовать нативный реестр моделей src/asset/dfo_model_def.h/.cpp
- **Источник:** SCOPE.md / PORT_NOTES.md (СЛОВО ВЛАДЕЛЬЦА 25.12)

## Заметки
- 25.12: DF3C v2 (totalDelta + per-frame bounds/radius/delta), расширенный экспорт .dfscript (init/anim/aliases/surface_flags), нативный src/asset/dfo_model_def.{h,cpp}; 1790/1790 моделей EF2 и 2583/2583 клипа DF3C v2 валидны под ASan/UBSan
