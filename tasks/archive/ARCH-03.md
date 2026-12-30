---
id: "ARCH-03"
title: "Волна C холодного аудита: схлопывание дублей архитектуры"
status: completed
effort: xl
tags: ["arch", "аудит-/-волна-c-(архитектура-и-чистка)"]
phase: "m08-light-release"
completed_at: 2026-12-30
---

## Задача
Волна C холодного аудита: схлопывание дублей архитектуры (изоляция ODR sim_legacy_types.h в namespace hz_sim_legacy + единый viewContents для tr_underwater.h; один shared_ptr<const dfw::World> и один BVH-трейсер вместо 4x парсинга .dfw; снос фантомного LocalLink 176 КБ/кадр, 7.5 МБ cl.parseEntities и Trap(intptr_t[10]) в пользу прямого IClientGame + честный check_interface.py; вынос клиентских рэгдоллов/IK/дебриса из src/server/; снос ~12 000+ LOC мёртвого кода scriptthread.cpp/script_vm/dfscript_code/core/safe/JA; починка .github/workflows, local.sh, ef_asset_audit.py, PORT_NOTES/README/CREDITS)
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 30.12: «1. доводим до ума 2. идем ... 4. согласен. можешь сразу раскидать все по субагентам» (холодный аудит 7 субагентов 29.12)

## Заметки
- 30.12: СЛОВО ВЛАДЕЛЬЦА: «ок, тогда пока что гигиена + приватный репозиторий» — в Волне C возвращаем оригинальный копирайт Ritual Entertainment на 65 нарезанных в GAME-10 файлов src/game/sim/ и честно фиксируем EF2 1.10 Mod SDK в CREDITS.md/LICENSE; единый бинарь hazard.exe сохраняется, репозиторий остаётся приватным.
- 30.12: Волна C холодного аудита выполнена (4 параллельных субагента + ODR-фикс): (1) LocalLink gamestate -> std::unique_ptr (убрано 176 КБ / 5 483 std::string на кадр), удалён мёртвый 7.5 МБ cl.parseEntities[32768], воскрешён Vulkan underwater post-pass (HazardServer::PointLiquidContentsDf3 -> rd.viewContents), farplane fog переведён из строкового snprintf в типизированные поля refdef_t, удалён мёртвый snapshot_s из cg_public.h (потолок check_interface опущен 394 -> 356); (2) внедрён потокобезопасный 1-слотовый кэш dfw::ReadCached + ClearWorldCache (4x -> 1x парсинг .dfw на загрузке карты, 0 МБ удержано после RE_LoadWorldMap), убран JA-алиасинг ключей в dfw.cpp; (3) снесено ~8.9k LOC мёртвого кода из src/ (scriptthread.cpp, src/core/safe/* + tests/safe/*, snd_dsp.h + snd_dsp_test, atst_drivable*, icons.rml/model.rml; перенос script_vm/dfscript_code в tools/migrate/; замена иконок светового меча в sdl_icon.h на HAZARD_WINDOW_ICON); (4) разведены все 9 коллидирующих глобальных тегов структур/enum в sim_legacy_types.h + sim_public.h (hz_sim_*); (5) лицензионная гигиена по решению владельца 30.12 (восстановлен копирайт Ritual Entertainment 1998-2003 на всех 23 split-файлах src/game/sim/*.cpp, обновлены CREDITS.md, third_party/README.md, README.md, PORT_NOTES.md; репозиторий остаётся приватным); (6) починены .github/workflows/{ci,engine}.yml, tools/ci/local.sh, tools/ci/check_sources.py (358/358 файлов / 13 списков), tools/ci/check_dfscripts.py (6 repo + 6 770 data) и tools/verify/ef_asset_audit.py (паритет кампаний, 10 паков субтитров EF1, 0 dm_*).
