---
id: "NPC-01"
title: "Добавить состояние покоя для серверных трупов в NPC.cpp (без Jolt)"
status: completed
effort: s
tags: ["npc", "геймплей"]
phase: "m07-physics-play"
completed_at: 2026-12-17
---

## Задача
Перевести улёгшиеся серверные трупы в NPC.cpp в состояние покоя (пропускать CorpsePhysics/ClientThink при groundEntityNum!=NONE и нулевой скорости после окон nonsolid/dismember, будить при уроне/потере опоры) и звать Icarus->Update только при IsRunning (Jolt-рэгдолл клиентский)
- **§:** 7
- **Источник:** решение
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: засыпание тел штатное в Jolt (MIT); снятие ICARUS — наше
- **Файл:** src/game/common/sim/NPC.cpp

## Заметки
- Сто трупов = сто ClientThink в кадр
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/game/NPC.cpp:89-93 `void CorpsePhysics( gentity_t *self ) { memset( &ucmd, 0, sizeof( ucmd ) ); ClientThink( self->s.number, &ucmd );` games/ja/game/NPC.cpp:206-210 `self->nextthink = level.time + FRAMETIME/2;` ... `//run physics at 20fps` `CorpsePhysics( self );` games/ja/game/NPC.cpp:212-215 `if ( self->NPC->nextBStateThink <= level.time ) {//run logic at 10 fps` ... `IIcarusInterface::GetIcarus()->Update( self->m_iIcarusID );` games/jo/game/NPC.cpp:2031 — тот же `nextthink = level.time + FRAMETIME/2` во второй игре. Ни «покоя», ни снятия физики нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: CorpsePhysics и ICARUS у трупов работают по-прежнему (сверка 27.08), коммитов нет. Снятие ICARUS с тела нужно проверить против скриптов, ждущих на мёртвой сущности (EVO-01, поведение).
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью M-задач)): сжато до S и перецелено на чистый Q3 NPC.cpp (PHY-04 клиентский).
- 17.12: добавлен NPC_CorpseCanSleep() в NPC.cpp: после окон 500ms nonsolid и 3000ms dismember улёгшиеся на ENTITYNUM_WORLD трупы с нулевой скоростью пропускают CorpsePhysics/ClientThink (будятся автоматически при скорости/потере опоры, сохраняют AddSightEvent) и вызывают UpdateEntity только при IsRunning.
