---
id: "ENG-24"
title: "Не архивировать com_maxfps < 0, починить width {"
status: completed
effort: s
tags: ["eng"]
completed_at: 2026-12-21
---

## Задача
Не архивировать com_maxfps < 0, починить width { ... } в efx_convert (66 Line-эффектов) и перенастроить Mie-конус godrays (VOL-27)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 21.12
- **Файл:** src/core/cvar.cpp, tools/migrate/efx_convert.cpp, src/dffx/dffx_parser.cpp, src/render/vulkan/tr_godrays.h, assets/shaders/glsl/godrays_march.frag, tests/dffx_parser_test.cpp, tests/godrays_test.cpp

## Заметки
- 21.12: (1) Cvar_WriteVariables в src/core/cvar.cpp больше не сохраняет com_maxfps < 0 (бенч-режим 33 ms/кадр) в config.cfg; почищен /mnt/f/user/jo/config.cfg. (2) Починена конвертация width { ... } -> size { ... } и безопасный пропуск неизвестных { ... } блоков в tools/migrate/efx_convert.cpp (плюс алиас width в dffx_parser.cpp), перегенерированы 66 сломанных Line-эффектов (35 JO + 31 JA, включая blaster/shot и bryar/shot; бэкап в temp/df3/backup/efx-line-21-12). (3) Вариант А для VOL-27 godrays: направленный Mie-конус (g=0.78, ambientFloor=0.02, smoothstep(-0.10, 0.65, cosTheta) с ранним выходом спиной к солнцу, плавный старт дистанции 64..1024, небо *0.35, множитель 0.16). Тесты dffx_parser_test и godrays_test проверены red->green.
