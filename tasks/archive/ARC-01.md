---
id: "ARC-01"
title: "Вынести render-поля saberTrail_t из q_shared.h и удалить мёртвый gclient_t::saberTrail"
status: completed
effort: s
tags: ["arc", "архитектура"]
phase: "m04-core-clean"
completed_at: 2026-12-17
---

## Задача
Разделить render-состояние следа сабли (lastTime/base/tip/oldPos/oldNormal/haveOldPos) из src/core/q_shared.h / playerState_t в cgame, удалить неиспользуемый дубль gclient_t::saberTrail (DF3_SAVE_FORMAT_VERSION +1); Ghoul2 уже удалён в MDL-05
- **Источник:** роадмап §2
- **Источник кода:** ИСТОЧНИК ВНЕ ИГР 08.09: границу слоёв держат ПРОВЕРКОЙ, а не аудитом: тест архитектуры, падающий при нарушении зависимости. Приём из корпоративной разработки (ArchUnit и родственные), у нас ложится в CI. По нашему же правилу: проверка, которую не видели падающей, — не проверка
- **Эпик: разбор:** слои
- **Файл:** src/core/q_shared.h; src/game/common/sim/g_shared.h; src/game/common/cgame/cg_players.cpp

## Заметки
- ghoul2_shared.h (811 строк) лежит внутри code/game; G2_bones.cpp зовёт ri.SV_Trace; cgame хранит saberTrail_t внутри playerState_t
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Ghoul2 выделен в отдельный модуль code/ghoul2, файл вырос до 822 строк, а вызов трассировки идёт напрямую SV_Trace, а не через `ri.SV_Trace` — две из трёх улик в заметке устарели. Третья (saberTrail_t внутри playerState_t) по-прежнему верна. ДОКАЗАТЕЛЬСТВО: файл переехал: code/ghoul2/ghoul2_shared.h (822 строки), каталога code/game больше нет. code/ghoul2/G2_bones.cpp:2620 `SV_Trace( results, start, mins, maxs, end, ENTITYNUM_NONE, contentmask, G2_NOCOLLIDE, 0 );` — вызов прямой, без `ri.`. Но code/qcommon/q_shared.h:922 `saberTrail_t trail;` внутри bladeInfo_t → :1733 `TSaberInfo saber[MAX_SABERS];` в playerState_t, и games/ja/cgame/cg_players.cpp:6925 читает `client->ps.saber[saberNum].blade[bladeNum].trail`.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «переформулировать», уверенность средняя. ОСНОВАНИЕ: Предмет жив, но формулировка размыта и дублирует ARC-02: механизм «проверка, а не аудит» уже есть — tools/ci/check_layering.py (см. ARC-02); посылка «после снятия DLL-границы» не подтверждена (игровые библиотеки по-прежнему две). Из трёх улик 27.08 живы две: G2_bones зовёт SV_Trace напрямую, saberTrail_t внутри playerState_t; пути старые (REPO-01). ПРАВКА: частично; задача: «Два нарушения слоёв под check_layering: src/render/ghoul2/G2_bones.cpp зовёт серверный SV_Trace; saberTrail_t (данные отрисовки) внутри playerState_t в src/core/q_shared.h — вынести или записать в layering_baseline.txt с причиной»; общий аудит — в ARC-02.
- ПЕРЕФОРМУЛИРОВАНА 24.09 по ревью 23.09, прежняя формулировка: «Держать границу render/ и game/ после снятия DLL-границы»
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12: «список ок, со всем согласен»): исключить ghoul2 (сносится в MDL-05), оставить только saberTrail_t.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S, снят фейковый блокер CI-45 (check_layering проверяет только #include и не ловит saberTrail_t).
- 17.12: Already completed in MIG-04 (save format v37): saberTrail_t removed from q_shared.h/playerState_t and gclient_t, client-side df3::SaberTrailStore in cg_players.cpp owns trail state.
