---
id: "ENG-10"
title: "Перейти на прямую передачу snapshot_t в памяти и обновить ленты"
status: completed
effort: m
tags: ["eng", "сервер/ядро"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Заменить сериализацию сетевых пакетов на прямую передачу snapshot_t в памяти между сервером и клиентом (после чистки MP-хвостов ENG-18) и перезаписать эталоны лент DET-03
- **Источник:** аудит OPS-05 26.10 (docs/DF3/DF3-Audit-2026-10.md §7)
- **Пачка/находка:** аудит 26.10 #10

## Заметки
- АУДИТ OPS-05 26.10, docs/DF3/DF3-Audit-2026-10.md §7 #10: серьёзность важно; зона сервер/ядро; доказательство: `22-server-save.md` #1, `21-core.md` #3; связано: FND-119, DET-03.
- СЛОВО ВЛАДЕЛЬЦА 26.10 (развилка 2, сетевой слой одиночной игры): «убираем». Меняет ленты повторов (DET-03) — перезапись эталонов лент в той же пачке.
- 30.11 (REG-CLEAN, поглощает LIM-16): учесть, что sv_savegame.cpp:325,1044 читает HP игрока из svs.clients[0].frames[...]; также снимает cl_parse.cpp:259 areamask OOB.
- 03.12 (аудит остатков MP, СЛОВО ВЛАДЕЛЬЦА 03.12): при сносе сетевого слоя убрать также сервер-браузер GameSpy/QSpy (SVC_Status/SVC_Info, getstatus/getinfo, sv_maxclients в src/server/sv_main.cpp:176-282), мёртвый challenge/echo-хендшейк (CA_CONNECTING/getchallenge/challengeResponse/echo в src/client/cl_main.cpp:510-643 и challenge_t в src/server/server.h:142-146), мёртвый download (client_t::download* в sv_client.cpp:168-170 и svc_download в cl_parse.cpp:40) и нечитаемый cvar snaps под Com_IsOutcast() в cl_main.cpp:1245-1248.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): разбито на ENG-18 (M, снос MP-хвостов) -> ENG-10 (M, прямой snapshot_t).
- 17.12: сетевой loopback-слой (msg.cpp, net_chan.cpp, битовая дельта-сериализация playerState_t/entityState_t/usercmd_t) полностью заменён прямой типизированной очередью в памяти (src/core/local_link.{h,cpp}); закрыто нарушение слоёв core -> engine в msg.cpp; ленты повторов DET-03 (smokereplay/smokejoreplay) проверены и зелёные
