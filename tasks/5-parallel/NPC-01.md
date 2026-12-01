---
id: "NPC-01"
title: "«Покой» для улёгшихся тел"
status: pending
effort: m
tags: ["npc", "геймплей"]
phase: "7 Геймплей"
---

## Задача
«Покой» для улёгшихся тел: снять физику и ICARUS
- **§:** 7
- **Источник:** решение
- **Источник кода:** ПЕРЕСМОТРЕНО 08.09 без оглядки на легаси: засыпание тел штатное в Jolt (MIT); снятие ICARUS — наше

## Заметки
- Сто трупов = сто ClientThink в кадр
- СВЕРКА 27.08 по дереву cd9d076: ЖИВА. ДОКАЗАТЕЛЬСТВО: games/ja/game/NPC.cpp:89-93 `void CorpsePhysics( gentity_t *self ) { memset( &ucmd, 0, sizeof( ucmd ) ); ClientThink( self->s.number, &ucmd );` games/ja/game/NPC.cpp:206-210 `self->nextthink = level.time + FRAMETIME/2;` ... `//run physics at 20fps` `CorpsePhysics( self );` games/ja/game/NPC.cpp:212-215 `if ( self->NPC->nextBStateThink <= level.time ) {//run logic at 10 fps` ... `IIcarusInterface::GetIcarus()->Update( self->m_iIcarusID );` games/jo/game/NPC.cpp:2031 — тот же `nextthink = level.time + FRAMETIME/2` во второй игре. Ни «покоя», ни снятия физики нет.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: CorpsePhysics и ICARUS у трупов работают по-прежнему (сверка 27.08), коммитов нет. Снятие ICARUS с тела нужно проверить против скриптов, ждущих на мёртвой сущности (EVO-01, поведение).
