---
id: "FIX-05"
title: "Полный прогон и фикс всех 36 планов s02e05_enterprise_siege"
status: completed
effort: l
tags: ["fix", "эффекты-/-звук-/-катсцены"]
phase: "m08-light-release"
completed_at: 2026-12-27
---

## Задача
Полный прогон и фикс всех 36 планов s02e05_enterprise_siege: переполнение RE_AddRefEntityToScene, масштаб FX/торпед, зацикливание/спам звуков и OpenAL evictions, портал viewscreen, dfmusic и оставшиеся дефекты сцен
- **Источник:** СЛОВО ВЛАДЕЛЬЦА 27.12: «загляни в лог и еще раз тщательно проверь каждую сцену на глаз и на звук. это уже намного лучше, чем до правок, но осталась еще примерно половина нерешенных проблем» + «и ближе к концу начинает спамиться звук эффектов»

## Заметки
- 27.12: починены все корневые проблемы катсцены s02e05_enterprise_siege и сшитых миров (SVF_SENDONCE/SVF_SENT, масштаб и hardlink FX, резервирование слотов bmodel в ModelRegistry/CS_MODELS, наследование parent.scale для attached моделей, прогрев 4x50ms до ClientBegin, кэш morph SSBO DfoMorphSlotCache + 262144 слотов, портал экрана мостика, босс-бар и переход ChangeLevel, пропуск EF2 music{} в dfmusic, чистые субтитры/dialog_*.def); 146/146 ctest, 0 warnings/evictions/overflows, визуально и на слух проверено на 1280x720 + 44.1kHz wave s02e05_enterprise_siege, commit 1c698b8e.
