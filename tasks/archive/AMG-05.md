---
id: "AMG-05"
title: "Смигрировать и собрать оставшиеся 58 SP-карт JO/JA в data/"
status: completed
effort: l
tags: ["amg", "ассеты"]
phase: "m02-world-maps"
completed_at: 2026-12-15
---

## Задача
Пакетная миграция и компиляция оставшихся 58 одиночных карт JO/JA (df3migrate bsp -> df3convert level -> df3bake) в data/{jo,ja}/{level,light}/
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 08.12: ревью XL-задач
- **Файл:** tools/migrate/, tools/convert/, data/

## Заметки
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «2. снимаем и закрываем с выносом»): выделено при закрытии зонтика AMG-01; пока собрана только ja/level/yavin1b.dfw.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): добавлен блокер FMT-19 (выделен из FMT-15); FMT-20 (MAX_QPATH) отвязан от AMG-05.
- 15.12 (74bd4345): все 24 SP-карты JO (в 10 планет) и все 34 SP-карты JA смигрированы в data/{jo,ja}/level/*.dfw с .dfnav и draft .dfl, 0 .pk3, 100% smoke PASS.
