---
id: "REF-05"
title: "Волна R2.1: чистка опкодов/таблиц Morpheus VM и мёртвого кода движка"
status: completed
effort: m
tags: ["ref", "engine"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Волна R2.1: чистка Morpheus VM (OP_NOT_S -> def_string, снятие magic [99] с pr_opcodes[], удаление ddef_t/MAX_FRAMES/MAX_ERRORS/#if 0, инициализация dfunction_t/def_t, bounds checks в Lexer) при 100% сохранении семантики .dfscript и зачистка мёртвого кода движка (scope_guard.h, statindex.h, persistence.cpp, #if 0 в рендере)
- **Файл:** src/game/fgame/game/{compiler,program,interpreter,lexer}*, src/core/, src/render/vulkan/

## Заметки
- 29.12: REF-05 closed — Morpheus VM OP_NOT_S -> &def_string, pr_opcodes[] + OP_COUNT/PrintStatement bounds, dead ddef_t/MAX_FRAMES/MAX_ERRORS/commented VM stubs purged, Lexer token bounds checked; deleted scope_guard.h, statindex.h, persistence.cpp (+PD_Store/PD_Load), dead #if 0 in vulkan, unused Q3/JA structs in core/qfiles.h; fixed bg_pmove.cpp C4805; ctest 156/156 + hz_server_test + 7/7 CI gates pass.
