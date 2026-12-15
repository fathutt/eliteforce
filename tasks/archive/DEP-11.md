---
id: "DEP-11"
title: "Windows-сборка на Build Tools 2026 - не проверена"
status: completed
effort: xs
tags: ["dep", "зависимости"]
phase: "m09-dist-release"
completed_at: 2026-12-15
---

## Задача
Windows-сборка на Build Tools 2026 - не проверена
- **Источник:** заявка 25.08
- **Файл:** third_party/libjpeg-turbo/CMakeLists.txt
- **Эпик: разбор:** Windows-сборка на Build Tools

## Заметки
- ЗАЯВЛЕНО 25.08: 'я обновил Build Tools for Visual Studio на машине до версии 2026'. Это ЕДИНСТВЕННЫЙ компилятор, которым собирается то, во что он играет, и его нет ни в одной нашей полосе: CI и стенд - gcc и mingw, MSVC не собирается нигде. Причина записать это сейчас, а не когда сломается: за последние сутки в дерево вошёл third_party/libjpeg-turbo с рукописным CMakeLists, в котором есть ветки именно под MSVC (__forceinline, __declspec(thread), _CRT_SECURE_NO_WARNINGS), и они не проверены ничем. Плюс CMake 4 уже показал, что у tools/winsymbol нет project() - директория, которая конфигурируется только на Windows. Работа: получить от заявителя лог сборки на 2026 и завести полосу, которая хотя бы конфигурирует дерево генератором Visual Studio, если найдётся способ это сделать без самой MSVC.
- СВЕРКА 27.08 по дереву cd9d076: ЧАСТИЧНО. Утверждение «MSVC не собирается нигде» неверно: полоса Visual Studio 17 2022 существует и компилирует MSVC-ветки libjpeg-turbo, а отсутствие project() у winsymbol починено. Остаётся только узкая часть - Build Tools 2026 конкретно не проверены ничем. ДОКАЗАТЕЛЬСТВО: .github/workflows/ci.yml:141 `- os: windows-2022` и :195 `${{ runner.os == 'Windows' && '-G "Visual Studio 17 2022" -A x64` - полоса с настоящим MSVC есть с a21f2d3 (2026-08-09), она собирает и third_party/libjpeg-turbo (tools/ci/check_msvc.py:31 "third_party/ ... is built by MSVC in CI already"); tools/winsymbol/CMakeLists.txt:35 `project(JkxWinSymbol LANGUAGES CXX)` - дыра из заметки закрыта (598996f, 25.08), ci.yml:1386 конфигурирует его отдельно.
- РЕВЬЮ 23.09, ПРИНЯТО ВЛАДЕЛЬЦЕМ 24.09: вердикт «актуальна», уверенность средняя. ОСНОВАНИЕ: Сверка 27.08 сузила строку правильно: MSVC 2022 в CI есть, не проверены только Build Tools 2026 на машине владельца; в состоянии проекта следов проверки не найдено.
- 08.12 (СЛОВО ВЛАДЕЛЬЦА 08.12 (ревью S/XS-задач)): снят закрытый блокер CI-48, сжато до XS (1 проверка сборки на Windows Build Tools 2026 владельцем).
- 15.12 (7317b9bb): Windows MSVC Release (df3, jagame, jogame, libjpeg-turbo, ctest) многократно и чисто собирается на Visual Studio 2026 Build Tools v18.9.2 / MSVC 14.51 через rtx_build_r3.bat.
