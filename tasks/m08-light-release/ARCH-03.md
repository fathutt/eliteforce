---
id: "ARCH-03"
title: "Волна C холодного аудита: схлопывание дублей архитектуры"
status: pending
effort: xl
tags: ["arch", "аудит-/-волна-c-(архитектура-и-чистка)"]
phase: "m08-light-release"
---

## Задача
Волна C холодного аудита: схлопывание дублей архитектуры (изоляция ODR sim_legacy_types.h в namespace hz_sim_legacy + единый viewContents для tr_underwater.h; один shared_ptr<const dfw::World> и один BVH-трейсер вместо 4x парсинга .dfw; снос фантомного LocalLink 176 КБ/кадр, 7.5 МБ cl.parseEntities и Trap(intptr_t[10]) в пользу прямого IClientGame + честный check_interface.py; вынос клиентских рэгдоллов/IK/дебриса из src/server/; снос ~12 000+ LOC мёртвого кода scriptthread.cpp/script_vm/dfscript_code/core/safe/JA; починка .github/workflows, local.sh, ef_asset_audit.py, PORT_NOTES/README/CREDITS)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. доводим до ума 2. идем ... 4. согласен. можешь сразу раскидать все по субагентам» (холодный аудит 7 субагентов 29.12)

## Заметки
- 30.12: СЛОВО ВЛАДЕЛЬЦА: «ок, тогда пока что гигиена + приватный репозиторий» — в Волне C возвращаем оригинальный копирайт Ritual Entertainment на 65 нарезанных в GAME-10 файлов src/game/sim/ и честно фиксируем EF2 1.10 Mod SDK в CREDITS.md/LICENSE; единый бинарь hazard.exe сохраняется, репозиторий остаётся приватным.
