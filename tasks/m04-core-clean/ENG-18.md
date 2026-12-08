---
id: "ENG-18"
title: "Снести мёртвые MP-хвосты, хендшейк, download/snaps и починить areamask"
status: pending
effort: m
tags: ["eng", "ядро"]
phase: "m04-core-clean"
---

## Задача
Удалить мёртвые MP-хвосты (SVC_Status/Info, getchallenge/challengeResponse, qport, фрагментация, packetdup, svc_download, snaps), отвязать sv_savegame.cpp:331,1076 от svs.clients[0].frames и починить areamask без слома лент
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач
- **Файл:** src/core/net_chan.cpp, src/server/sv_main.cpp, src/client/cl_main.cpp, src/client/cl_parse.cpp, src/server/sv_savegame.cpp

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: ревью L-задач): срез 1/2 разбиения ENG-10 (старый «замер цены» снят — решение убирать принято 26.10).
