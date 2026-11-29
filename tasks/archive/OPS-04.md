---
id: "OPS-04"
title: "Перевод DF3 на схему «Cowork планирует, Claude Code пишет код»"
status: cancelled
effort: m
tags: ["ops", "процесс"]
phase: "8 Процесс"
cancelled_at: 2026-11-30
---

## Задача
Перевод DF3 на схему «Cowork планирует, Claude Code пишет код» (библия 20.10 «Роли», набор docs/SHARED/claude-code-kit)
- **Источник:** Слово владельца 22.10
- **Файл:** temp/df3/{DF3-State.md,queue.md,tasks/,push.sh,regbatch.py}, /root/repo01/red/{CLAUDE.md,.claude/}, claude/DF3-Start-Here.md
- **Пачка/находка:** Процесс 22.10

## Заметки
- СЛОВО ВЛАДЕЛЬЦА 22.10: «внимательно сверься с обновлениями в общих доках и с записками от DF2: у нас добавились новые правила и работу теперь ведем иначе - в cowork планирование и постановка задач, кодинг - в code. нужно перевести наш проект на новые рельсы»; «и обрати внимание, что добавились новые скиллы, общие для трех проектов + для каждого по отдельности»; «Code запускается из под wsl».
- 22.10: реестр переведён на один файл DF3-Backlog.xlsx (копия DF3-Backlog-05oct-ac.xlsx; старый DF3-Backlog.xlsx от 13.09 убран в _to_delete/df3-ops04-22oct/) + regbatch.py набора (бэкап сам); схема «новый файл на правку» отменена.
- 22.10: СДЕЛАНО в Cowork: регистр DF3-Backlog.xlsx + regbatch.py; temp/df3/{push.sh (ff /root/repo01/red → work/df3engine + Windows-git; --dry-run → PUSH-OK 8afca4db), queue.md, tasks/_template.md, DF3-State.md}; /root/repo01/red/{CLAUDE.md (+@/mnt/f/df_remake/CLAUDE.md, +@DF3-State.md, таблица zizi-skills по записке DF1 22.10), .claude/ (guard.py: OWN=df3 + запрет правок work/df3engine, проверен rc=2; навыки df3-wsl-run/commit-push/registry/session-close/audit/run-queue + общие df-owner-decision, df-neighbour-sync, ponytail)} — вне git через .git/info/exclude, исходник temp/df3/cc/kit/; claude/DF3-Start-Here.md сжат (прежний — docs/DF3/DF3-Start-Here-History-2026-10-22.md); DF3-Claude-Rules.md — раздел 22.10. Дерево Claude Code — /root/repo01/red (решение агента, не владельца: сборки и гейт уже там). Осталось: пилот — пачка saves-1 (tasks/FND-18, 19, 22, 25).
- 22.10: СЛОВО ВЛАДЕЛЬЦА 22.10: «да, сделай навыки. и zizi-skills я удалил». Навык Cowork df3-planning (по образцу df1-planning) — предложен владельцу на сохранение; раздел «Общие навыки (zizi-skills…)» убран из /root/repo01/red/CLAUDE.md и temp/df3/cc/kit/CLAUDE.md, пункт о записке DF1 22.10 в DF3-State.md снят.
- 26.10: владелец 26.10: «кстати df1 и df2 тоже переехали в wsl». Сверка: DF1 ADM-14 (23.10) — клон /root/df1/repo, DF2 OPS-97 (26.10) — клон /root/df2/repo; у обоих work/<proj>engine на F: — копия владельца, push.sh догоняет fast-forward (как у нас с 22.10). У DF2 в клоне CLAUDE.md, .claude и data — ссылки на F: (Cowork правит правила на диске без переустановки); у нас CLAUDE.md/.claude — копии из temp/df3/cc/kit, дерево /root/repo01/red. Предложено владельцу: ссылки вместо копий; имя /root/df3/repo — по его слову.
- 26.10: СЛОВО ВЛАДЕЛЬЦА 26.10: «ссылки да, переименование можно не делать». Сделано: правила Claude Code — F:\df_remake\work\df3engine\CLAUDE.md и .claude\ (exclude в work и в red), /root/repo01/red/CLAUDE.md и .claude — ссылки (как DF1 ADM-14, DF2 OPS-97); прежние копии из red — _to_delete/df3-ops04-links-26oct/red/; temp/df3/cc/kit → cc/kit-old-22oct (устарело). git status red и work чистые, guard rc=2 через ссылку. Клон остаётся /root/repo01/red.
- 30.11 (REG-CLEAN, STALE): воркфлоу Cowork/Claude Code/red/regbatch.py полностью замещен Antigravity WSL ivan (26.11) и OPS-06 (taskmd, 29.11). СЛОВО ВЛАДЕЛЬЦА 30.11: «1 да, 2 сносим в ui-20, 3 да и да, 4 да и да, 5 перецеливаем сразу, 6 да и да, 7 да, не принципиально, 8 да».
