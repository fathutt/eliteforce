---
id: "REF-07"
title: "Волна R2.3: глубокое переименование fgame -> sim и наследия Q3/EF2/OpenJK"
status: completed
effort: l
tags: ["ref", "engine"]
phase: "m08-light-release"
completed_at: 2026-12-29
---

## Задача
Волна R2.3: переименование модулей, каталогов и символов — fgame -> sim, выравнивание ~83 MixedCase/.hpp имён в snake_case/.h, переименование макросов/таргетов (InOpenJK/JK_VERSION/DF3Game/EF2_SINGLEPLAYER_ONLY -> HAZARD_*/HazardCGame), namespace ef2_sv/Ef2Server -> hz_sv/HazardServer, обновление CMake и CI-гейтов без смены CLASS_DECLARATION/EV_*
- **Файл:** CMakeLists.txt, src/, tests/, tools/ci/, tools/verify/

## Заметки
- 29.12: Волны R2.3 завершены — src/game/fgame/ перенесён и выровнен в src/game/sim/ (удалены exec/gamedefs.h и неиспользуемые shared/qcommon/*, ~83 MixedCase/.hpp приведены к snake_case/.h, legacy-стабы переименованы в sim_*/player_move*); CMake/версионные макросы переведены на HAZARD_*/HazardCGame/HazardVulkanRenderer/hz_physics; ef2_sv/Ef2Server/ef2_diag/Ef2DffxHost/kEf2*/Ef2Cg_*/Df2Dfo* переименованы в hz_sv/HazardServer/hz_diag/HazardDffxHost/kHz*/HzCg_*/Dfo*; синхронизированы тесты, docs и CI-чекеры/бейзлайны (check_sources, check_layering, check_interface, check_names, check_strings). 156/156 ctest PASS, hz_server_test PASS, 0 файлов >2500 LOC, 0 предупреждений, все CI-гейты 0.
