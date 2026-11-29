---
id: "STR-03"
title: "check_diagnostics.py: vk_debug с WARNING/ERROR"
status: completed
effort: s
tags: ["str", "гейты"]
---

## Задача
check_diagnostics.py: vk_debug с WARNING/ERROR — ошибка сборки
- **§:** 39
- **Блокер:** STR-02
- **Источник:** находка 1

## Заметки
- Ратчет, как check_strings.py
- СВЕРКА 27.08 по дереву cd9d076: СДЕЛАНА. гейт написан и включён и в CI, и в local.sh. Сделан жёстче, чем просили в строке: не ратчет с базой, а безусловная ошибка сборки (в шапке скрипта: "So it is a gate rather than a habit"). ДОКАЗАТЕЛЬСТВО: tools/ci/check_diagnostics.py существует; :36 `ADDRESSED = re.compile(r'vk_debug\s*\(\s*(?:S_COLOR_\w+\s+)?"\s*(WARNING|ERROR|FAILED)\b', re.IGNORECASE)` и `return 1` при находке; .github/workflows/ci.yml:68-70 "Diagnostics the user can actually see" / `run: python3 tools/ci/check_diagnostics.py .`; tools/ci/local.sh:448 то же.
