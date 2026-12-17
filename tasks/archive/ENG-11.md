---
id: "ENG-11"
title: "Удалить мёртвый код платформы и остатки OpenGL (список раздела 5)"
status: completed
effort: m
tags: ["eng", "ядро"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Удалить мёртвый код платформы и остатки OpenGL (список раздела 5)
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #24

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #24: серьёзность желательно; зона ядро; доказательство: `21-core.md` #4–6, 10–12; связано: —.
- 30.11 (REG-CLEAN, влито ARC-05): добавить удаление несобираемых con_win32.cpp (заодно убирает A2611-14) и snapvector.cpp, плюс мертвый safe/memory.h и SV_RemoveOperatorCommands.
- 03.12 (аудит остатков MP, СЛОВО ВЛАДЕЛЬЦА 03.12): добавить в чистку мёртвого кода — MP wireframe automap / roof cull (~500 строк, 5 cvar r_autoMap*/r_cullRoofFaces, неопределённый RDF_AUTOMAP в src/render/vulkan/tr_world.cpp:151-1429, tr_scene.cpp:844, tr_init.cpp), DumpNonPure / sv_pure в tr_cache.cpp:310-335 и tr_init.cpp:2683-2684, 4 проверки несуществующего cvar "dedicated" (G2_API.cpp:2493,2593, vk_image.cpp:3147, tr_ghoul2.cpp:2116), ветки #ifdef DEDICATED и мёртвый sv_pure в src/platform/sys/ (sys_main.cpp, con_tty.cpp, sys_win32.cpp, sys_loadlib.h), нереализованные сетевые прототипы (Sys_SendPacket, Sys_StringToAdr, Sys_IsLANAddress, Sys_ShowIP, NA_IP/NA_BROADCAST/NA_BOT в src/core/qcommon.h:133-213 и sys_public.h:31-153), а также 9 неиспользуемых MP-переменных в CMakeLists.txt:301-311 (MPEngine, MPDed, MPGame, MPCGame, MPUI, MPRend2, MPBotLib, AssetsPk3, SharedLib).
- 03.12 (аудит AI/ботов, СЛОВО ВЛАДЕЛЬЦА 03.12): добавить микро-хвосты MP-ботов — SVF_BOT (src/engine/api/g_public.h:37, src/server/sv_snapshot.cpp:668, нигде не ставится), комменты SV_BotFrame (src/server/sv_main.cpp:508) и sv_bot.cpp (src/server/sv_ccmds.cpp:95).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): подтверждена M, дедуп с ENG-16 (files.cpp fs_copyfiles/FS_GetModList и CVAR_*INFO отданы ENG-16). pc_parse.cpp, limited_vector.h, G2_API.cpp, tr_ghoul2.cpp уже удалены; перед троганием con_tty.cpp проверить headless-стенд.
- 17.12: Deleted dead files con_win32.cpp, snapvector.cpp, and safe/memory.h; removed OpenGL CMake/SDL/window leftovers, MP wireframe automap/roof-cull cvars and RC_AUTO_MAP, DumpNonPure/sv_pure, DEDICATED branches, unused net/DLL-loader prototypes, SV_RemoveOperatorCommands, SVF_BOT, and 9 unused MP CMake variables.
