---
id: "MAT-06"
title: "Расширить PBR-карты (_n+height, _orm) для скал и стен Yavin"
status: pending
effort: s
tags: ["mat"]
phase: "m05-render-core"
---

## Задача
Расширить PBR-карты (_n+height, _orm) для скал и стен Yavin
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 13.12 (плейтест PIL-04)
- **Файл:** data/ja/texture/yavin/*.dfm, data/ja/model/map_objects/yavin/*.dfm
- **Источник кода:** ours

## Заметки
- 13.12 (СЛОВО ВЛАДЕЛЬЦА 13.12, плейтест PIL-04): добавить карты нормалей с height-каналом в альфе и _orm для ключевых мировых материалов без нормалей (ymix, t_rockwall1, stonewall2, obsidian_templebasic2) и подстроить roughness у streakshale_orm (сейчас 0.89-0.99 убивает микро-блики) после внедрения POM (GEO-03).
