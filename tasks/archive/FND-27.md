---
id: "FND-27"
title: "Постоянные данные Ghoul2: буфер течёт на каждый vid_restart и не"
status: completed
effort: s
tags: ["fnd", "ghoul2"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
Постоянные данные Ghoul2: буфер течёт на каждый vid_restart и не восстанавливается; после 16 перезапусков - красная ошибка
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/render/ghoul2/G2_API.cpp:572-620; tr_init.cpp:2480
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S18; рабочий ключ S18). Тяжесть: утечка. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 30.11 (REG-CLEAN, P0): добавить фикс NULL deref singleton->GetSerializedSize() в G2_API.cpp:600 при vid_restart до создания G2-модели (A2611-07).
- 04.12: удалён мёртвый DLL-reload путь SaveGhoul2InfoArray/RestoreGhoul2InfoArray и type-punning сериализация (-244 строки в G2_API.cpp/G2.h/tr_init.cpp), протекавший в PD_Store на каждый vid_restart и падавший после 16 рестартов (и путь A2611-07 NULL singleton); 20x vid_restart чисто; commit a58eff33
