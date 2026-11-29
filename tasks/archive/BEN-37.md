---
id: "BEN-37"
title: "Пять гейтов обходили каталог с именем ровно build"
status: completed
effort: s
tags: ["ben", "стенд"]
---

## Задача
Пять гейтов обходили каталог с именем ровно build
- **Источник:** находка 26.08
- **Файл:** tools/ci/check_ascii.py, check_layering.py, check_savegame_cvars.py, check_cvar_strings.py, check_sources.py

## Заметки
- В .gitignore написано /build*/, а у сборочного дерева на машине имя build-msvc. ASCII-гейт нашёл в нём 307 не-ASCII символов в 32 чужих файлах (фамилия в лицензии trompeloeil, эмодзи и хирагана в бенчмарке RmlUi, типографика в JSON-реестре Vulkan) и остановил полный проход до первого лейна - при том что в песочнице, где такого каталога нет, всё зелено. Правило стало ПРЕФИКСОМ в пяти местах. Коммит d0b5af5.
