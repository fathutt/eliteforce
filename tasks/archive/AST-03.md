---
id: "AST-03"
title: "Лаунчер: одна точка входа на две игры"
status: completed
effort: l
tags: ["ast", "оболочка"]
---

## Задача
Лаунчер: одна точка входа на две игры
- **§:** 11
- **Источник:** заявка

## Заметки
- Или отдельный бинарь, или движок сам показывает выбор
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. Лаунчер написан и собирается: отдельный бинарь `jkx_launcher` (2112 строк в code/launcher), ищет установки обеих игр по реестру, опознаёт их по содержимому pk3, показывает окно с кнопкой на игру и запускает нужный движок. Выбран первый из двух вариантов заметки. ДОКАЗАТЕЛЬСТВО: code/CMakeLists.txt:446-455 `# One command that works out which game a directory holds and starts the matching engine. It is a separate binary` ... `set(LauncherName "jkx_launcher")` code/launcher/jkx_launcher.h:38-47 `int Launcher_Search(...)` / `int Launcher_Identify( const char *path, launcherFound_t *out );` code/launcher/jkx_launcher.h:66-79 `// Directories the system's own records say a game might be in ... Zero everywhere except Windows, where the registry is.` / `int Launcher_ChooseInWindow( launcherFound_t *found, int *count, int max );`
