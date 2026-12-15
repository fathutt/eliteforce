---
id: "NAV-04"
title: "Авто-масштабирование tileSize в df3convert nav_build для больших открытых карт"
status: completed
tags: ["nav"]
completed_at: 2026-12-15
---

## Задача
Авто-масштабирование tileSize в df3convert nav_build для больших открытых карт (hoth2, t2_trip)
- **Источник:** Полная миграция JA (15.12)
- **Файл:** tools/convert/nav_build.cpp

## Заметки
- 15.12: Реализовано авто-укрупнение tileSize в tools/convert/nav_build.cpp; проверено на hoth2 (675 tiles, 32845 polys) и t2_trip (3122 tiles, 29227 polys); гейт policy/release/tests(84/84)/smokenav зелёный.
