---
id: "FND-14"
title: "Указатели, восстановленные из сейва (сущность, клиент, предмет, группа, машина)"
status: completed
effort: m
tags: ["fnd", "сохранения"]
phase: "1 Фундамент"
completed_at: 2026-12-04
---

## Задача
Указатели, восстановленные из сейва (сущность, клиент, предмет, группа, машина), проверены только assert; у машины assert ещё и с ошибкой на единицу
- **Источник:** находка 04.10 (аудит)
- **Файл:** src/game/ja/game/g_savegame.cpp:263-410
- **Пачка/находка:** Аудит 04.10

## Заметки
- НАЙДЕНО 04.10 (AUD-06, HEAD 193489b1; audD\saves.md S4; рабочий ключ S4). Тяжесть: падение/порча. Полный разбор с цитатой кода, путём достижения, правкой и проверкой - temp\df3\c1004\audD\ (или логи A2).
- 04.12: все 5 Get*Ptr (GetGEntityPtr, GetGroupPtr, GetGClientPtr, GetGItemPtr, GetVehicleInfoPtr) в едином common/sim/g_savegame.cpp переведены с assert на G_Error через g_save_ptrs.h; исправлен off-by-one vehicle index 0; запрещён NPC-сентинел -2 на игроке; save_ptrs_test; commit ca3e3fc5
