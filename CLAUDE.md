# Rules that have to be read before anything is done

This file is short on purpose. It holds only the things that have gone wrong
more than once, and only the ones where being told afterwards is too late.
Everything with room to breathe lives in the working documents in the
claude.ai project; this is the part that has to be in front of the eye.

## THE ALARM. Every stretch ends with one, ten minutes out

**The last action of every stretch is a ten-minute wake-up.** Not the last
useful action - the last action, after the push, after the backlog row, after
the summary. Nothing else goes between it and the end of the turn.

It is first in this file because forgetting it is the one mistake that erases
the others. This sandbox is reclaimed when it goes quiet: the working tree, the
scripts written this session and anything not yet delivered to his machine go
with it. A gate running on the rig keeps running and nobody comes back to read
it. The alarm is what brings the session back to its own work.

Write the wake-up so that a session with no memory can act on it: which log to
read, what the run was supposed to prove, what to do if it proved it, and what
to do if it did not. "Check the run" is not a wake-up; it is a note to somebody
who already knows what the run was.

Ten minutes whatever the run's length. A gate takes forty; the wake-up still
goes at ten, and the next one after it, because the point is that the session
stays alive and attended, not that the alarm lands on the finish line.

## The two machines

There are two, and they are not interchangeable.

**The sandbox** is a cloud container with **two cores**. Good for one lane, a
build, a probe, reading a frame. A single lane answers in about a minute.

**The user's machine** has **24 cores**, Ubuntu 24.04 under WSL, and everything
needed to build and run. A full sweep is around a hundred lanes and each lane
waits on frames in real time, so on two cores it is hours and on twenty-four it
is minutes.

**A full sweep goes on the user's machine. Always.** One command:

```
wsl -d Ubuntu-24.04 bash /mnt/f/df_remake/temp/df3/sweep_wsl.sh
```

It picks its own number of shards, and it writes the log back to
`F:\df_remake\temp\df3\sweep.log`, readable from here without going into WSL.
The sandbox keeps the single lanes.

## What a session costs, and where it goes

**30 August: under a day of work spent 18% of a WEEKLY budget, on the largest
plan there is.** Almost none of it went on work. It went on waiting, and on
waiting in the most expensive way there is.

**Do not poll.** A lane takes five to eight minutes in the sandbox, and it was
watched with `sleep 118` then a grep then "still running" then again - near a
hundred round trips, each one the whole conversation re-read to produce one line
saying nothing had changed yet. **One call per lane, waiting its whole length.**
Several lanes or several mutations: one script that runs them in sequence and
reports at the end, not one call each.

**Lanes belong on the user's machine when the bridge is up.** A lane is about
forty seconds there and eight minutes on two cores. Twenty-five lanes were run in
the sandbox on a day when the bridge was working the whole time. The rule at the
top of this file says a SWEEP goes there; so does anything that is going to be
run more than twice.

**MORE THAN ONE LANE GOES ON THE USER'S MACHINE.** Added 2 September, in his
words: "если прогнать нужно больше одной полосы, то гонять только на моей
машине." One lane in the sandbox is fine - it is the fastest way to check one
thing. Two is already the wrong machine.

The day this was written: a mutation run of three `smokeconfig` lanes took
fifteen minutes of waiting in the sandbox, and the same three are about two
minutes on twenty-four cores. The bridge was up the whole time. There is nothing
to weigh up here - a bundle and one `wsl` call is less work than the waiting it
replaces.

**A LANE CANNOT FINISH IN THE SANDBOX AT ALL, and the reason is not two cores.**
Measured three times on 13 September and then stopped, per the rule below. A
`smokescript` run was started detached, twice, and both times the log stopped
mid-lane with no exit line and no process left; a third attempt under `timeout`
was cut at its limit.

The distinguishing measurement is that a detached BUILD started the same day
ran to completion and wrote its own `EXIT 0`, in 380 seconds. A build is
processor-bound and finishes inside one active turn. A lane WAITS ON FRAMES IN
REAL TIME and wants forty minutes of wall clock, and a cloud container has no
wall clock between turns - it sleeps. So the question is never "is it
detached", it is "how much REAL time does this need".

The consequence, and it is narrower than it sounds: **the oracle for a C++
change here is a clean build from an empty directory**, which fits. Everything
that needs an engine actually running waits for the rig, where the same lane is
forty seconds. See BEN-92.

**AND THE CHEAP HALF OF THAT ORACLE IS TWO MINUTES, NOT SEVEN.** Added
15 September, after two red lanes in a row for compile errors a build would have
named instantly. `/tmp/df3-local/release` is a build tree already configured
against this source directory, and

```
cd /tmp/df3-local/release && nohup make -j2 jogamex86_64 > /tmp/jo.log 2>&1 &
cd /tmp/df3-local/release && nohup make -j2 jagamex86_64 > /tmp/ja.log 2>&1 &
```

rebuilds only what changed - about two minutes for the two game modules, which
between them carry every `games/` source including cgame. **It runs BEFORE the
bundle is built, every time a `.cpp` or a header moved.** A missed include
spelling and a missing `const` each cost a seven-minute round trip to the rig
that a two-minute build in here would have caught, and each of those round trips
also spends a lane the next piece of work then has to queue behind.

It does not REPLACE the lane: an incremental tree can be stale in ways a clean
one cannot, and only the lane runs the smoke stages. It is a filter, and the
thing it filters out - "does this compile at all" - is what red lanes are
actually made of.

DETACH IT, do not wrap it in `timeout`. A `timeout` that fires is a killed
build, and the rule below about killed builds is the same rule.

**Bounds are checked offline, against frames already on disk.** Eight bounds were
proved to bite in one command with no engine run at all, after a day of proving
them one lane at a time. If the question is "can this check fail", the answer is
usually in a screenshot that already exists.

**Three experiments, then stop and write it down.** The sun's disc took eight
build-run-measure cycles and produced no commit. After the third, the honest move
is a document that says what has been eliminated - the next session starts from
there instead of from nothing, and it costs a fiftieth as much.

## A retail measurement needs the retail files on a LINUX disk

**Measured 2 September: the same load, the same binary, the same map, is 9635 ms
with the assets linked from `/mnt/c` and 4060 ms with them copied into the WSL
filesystem.** Everything measured the first way is wrong by a factor of two and
a third, and wrong unevenly - the parts that touch files grow and the parts that
do not stay still, so the SHAPE of the profile is wrong too, not just the total.

Every `loadcost*.sh` and `retail*.sh` links the assets in with

```
cp -rsf /mnt/f/df_remake/retail/ja/GameData/base/assets0/. "$RUN/base/"
```

and `-s` makes SYMBOLIC links whose targets are on the Windows disk. Every open,
read and close the engine makes then crosses WSL's 9p bridge: 2.7 ms to open one
file and 0.7 ms to close it, against 45 microseconds for the whole read on ext4.

What that cost, before it was noticed: a day spent on "picture decoding is 37% of
the load and has to go on threads". It is 20%, and most of the 37% was the
bridge. Three separate designs were reasoned about on top of the wrong number.

**So: copy once into `/root/jkxretail`, link from there.** `loadcost12.sh` does
it and keeps the copy - 1.8 GB, and it checks free space first. A timing run
against `/mnt/c` is not a measurement of this engine.

## A measurement on the bench is a measurement of the bench

**2 September, three times in one day, in three different directions.** The
retail assets were behind WSL's 9p bridge, so everything touching a file was
inflated by a factor of two and a third. The loading screen's 603 ms turned out
to be 596 of llvmpipe and 5 of our own drawing. And decoding pictures is 833 ms
on the Linux bench and 1859 on Windows, because the Linux build links the SYSTEM
libjpeg-turbo with its SIMD and the Windows build compiled OUR copy, which was
built without it - so a whole line of work was closed on a number measured on the
platform nobody plays on. (DEP-13 vendored the assembly into our copy the same
week, and `tools/ci/check_jpeg_simd.py` now fails a build that loses it. The
lesson is the bench, not the library.)

Building a Windows package and running it on the machine with the card in it
takes about an hour, and it rewrote half the priorities. It also found a defect
no Linux lane could: `rename()` refuses to overwrite on Windows, so the atomic
config write committed that morning was silently a copy.

**3 September, a fourth time, and this one was one commit from costing a week.**
The retail on this machine is UNPACKED - `retailflat` is 22761 loose files and
`retail\jka\GameData\base` is `assets0..3` as directories. There is no `.pk3`
anywhere. So every load measurement taken until then was against a layout no
player has, and LOAD-06's 653 ms of failed lookups looked like it might belong
entirely to that.

The assets were packed into four real `.pk3` files - `F:\df_remake\temp\df3\retailpk3`,
built by `makepk3.sh`, 1.2 GB, and it stays - and the run repeated. The failing
opens turned out to be the game after all: `FS_AddGameDirectory` adds a pack
search path BESIDE the directory rather than instead of it, so 41922 failing
opens happen either way. But that was a measurement, not a deduction, and it
could have gone the other way.

The packed layout is 200 ms SLOWER than the flat one, all of it inflate, so
every load number from before 3 September is about six per cent low.

**A LOAD MEASUREMENT GOES AGAINST `retailpk3`.** The flat copy is for reading
retail files, not for timing the engine against them.

**6 сентября, и это уже пятый раз.** `retailflat/base` - это Academy И ТОЛЬКО
Academy: 34 карты в `maps/` плюс 23 в `maps/mp`, всего 57. Outcast лежит
отдельно, в `retail/jk2/GameData/base/assets0` и `assets2`, и это ещё 45 карт.
Две кампании вместе - 106 карт. Два опубликованных замера были подписаны «все
57 карт обеих игр», и обе подписи были неверны; у одного из них вывод от этого
поменялся по существу. Нашлось одной командой `ls`.

**Имя каталога с данными не говорит, чьи это данные.** Прежде чем подписать
число словами «обе игры», надо посчитать, сколько игр в том каталоге, из
которого оно взято.

**7 сентября, шестой раз, и три раза за один день.** Все три одной формы:
**величина названа раньше, чем выбран инструмент, которым её меряют.**

1. `retailflat` — каталог подписан не той игрой (выше).
2. Ссылки на строки Academy оказались строками Outcast: опасность одной игры
   проиллюстрирована кодом другой, у которой предела и не было.
3. «Массив анимаций стоил 1.67 МиБ КАЖДОМУ ФАЙЛУ СОХРАНЕНИЯ» — это размер
   массива **в памяти**, повторённый про файл без проверки. Чанки сохранения
   кодируются длинами серий на записи (`df3_saved_game.cpp`,
   `sv_compress_saved_games` умолчанием 1). Настоящий замер, тот же стенд, та
   же полоса, коммит до и коммит после: Academy 162099 -> 33459 байт, Outcast
   679358 -> 63472. Направление было верным, величина — выдуманной.

И два раза за тот же день **проверка смотрела не туда, где ответ**: мутация
искала сообщение движка в хвосте лога полосы, а `ERR_DROP` печатается и движок
идёт дальше; и мутация сравнивала размер файла сохранения на равенство, а размер
двигался от адреса кучи, попадавшего в файл.

**Правило: сначала назвать, ЧЕМ меряешь и что эта линейка не измеряет, и только
потом называть число.** Если число уже названо, а линейка не названа — это не
замер, это предположение с цифрой.

**So: before designing against a number, ask which of the machine it belongs to.
And a number that decides a day of work is worth a run on the real one.**

The route, once: `apt install g++-mingw-w64-x86-64 nasm` plus the SDL mingw
development package, `tools/ci/win_cross.sh`, `tools/package/assemble.py`, and
the `.exe` started through Desktop Commander with our package as `fs_basepath`
and the merged retail as `fs_cdpath` - basepath is searched first, so nothing has
to be copied. Seed `FETCHCONTENT_SOURCE_DIR_SDL3` and `_RMLUI` from COPIES of the
Linux tree's sources; pointing at the shared ones is how a sweep lost three
objects in August.

## Disk

**Free space on C: must not go below 70 GB.** Check before writing something
large, not after.

Core dumps are the biggest single source - one is the whole working set of a
crashed process, and the retail crash hunt produces them by the handful. They
stay off (`F:\df_remake\temp\df3\nodumps.sh`). If a stack is needed, ask for them to be
turned on for one run and then off again.

Deleting on the user's machine is not possible from here - `device_bash` has no
`rm`. Move unwanted files into a `_to_delete/` folder inside the same mounted
folder and say what is in it.

## Never kill a build, either

**A killed build leaves a corrupt precompiled header in the SHARED dependency
tree, and the next build fails somewhere else entirely.** Measured 1 September:
a run was stopped with `pkill` because a newer bundle superseded it, and the
next three builds died with

```
cc1plus: out of memory allocating 3386706919782613504 bytes
```

on RmlUi, in `/tmp/df3-local/deps/rmlui-build/.../cmake_pch.hxx` - a file that
belongs to no build tree in particular and outlives every one of them.

Let a run finish, or wipe `/tmp/df3-local` before the next one. Re-running on top
of the wreckage does not work and the error does not say why.

## Never edit while a run is going

**While a run is going, no file that run executes is touched.** Not
`tools/verify/smoke_headless.sh`, not `tools/ci/local.sh`, not the script that
launched the sweep, not a checker one of the lanes calls.

The narrow form of this rule - naming two files - was in this document and was
broken anyway, on the same day it was written, because the file being edited
was not one of the two named. That is what a rule stated too narrowly does: it
gets obeyed to the letter and the cost arrives anyway. It has cost two sweeps
now, each in the same shape - half the lanes measured against one version of a
check and half against another, and the report was a list of failures that did
not exist, which is worse than no report.

## What must never enter the repository

- **Game assets, in any form.** Reworded 13 September on the owner's word, and
  the rewording is the point: there is no line between "ours" and "retail".
  That distinction was an abstraction this project invented and did not need -
  it made the answer depend on who authored a file, which is not a question the
  build, the packager or anybody reading a path can answer.

  There are two kinds of content and the question is which kind a thing is:

  - **ENGINE DATA goes in the repository.** What the engine needs to run at
    all, authored here, small, and present in every installation: the vector
    atlas and the MSDF text behind the opening titles (UI-12), shaders, fonts,
    generated tables. This is why UI-12 was decided the way it was.
  - **GAME ASSETS NEVER GO IN THE REPOSITORY.** Maps, models, textures, sounds,
    scripts - whether they shipped with a game twenty years ago or were
    authored here last week for the patch. They live in `/data/`, which sits
    inside the checkout and is ignored by git, and they ship as data.

  Looking at game assets is allowed and always was; copying them into the tree
  is not. `/data/` is what makes that easy rather than awkward: a path in a
  script, a bench lane or a CMake rule can be written once and mean the same
  thing on every machine, without anything being committed.
- **id Tech 5 code, dhewm3, Doom 3 BFG.** GPLv3 against our GPLv2-without-"or
  later". Read for ideas, never copy. Quake3e and SomaZ/OpenJK are GPLv2 and
  safe. Jolt, RmlUi, lunasvg, plutovg are MIT; SDL3 is zlib; all compatible.
  Apache-2.0 is not, except Vulkan-Headers, which is `Apache-2.0 OR MIT`.
  HBAO+ is proprietary - not one line.
- **DF2 (DFX) is compatible in both directions** - both trees are GPL v2 without
  "or later", so code may move freely. **The evidence is stated here rather than
  linked**, because it used to be a path into the other project's document
  namespace and that namespace is being renamed by its own sessions - the link
  dangled once already and would have dangled again:

  `LICENSE.txt` at the root of this tree is GNU GPL version 2, and our own files
  carry "version 2 as published by the Free Software Foundation" with no "or
  later"; DF2's decision C settled on exactly that wording, checked against the
  tree on 22 August. Inherited id code (`tr_shadows.cpp` and anything else under
  a Quake III header) is GPLv2 "or later", which is compatible in this direction
  because "or later" permits distribution under v2.

  **The lesson, and it is the reusable half:** a standing rule must not depend on
  a path somebody else owns. If the evidence is one paragraph, put the paragraph
  in the rule.

- **DF1 is compatible too, and the evidence goes here for the same reason.**
  Asked on 6 September, when the owner said to take DF1's menu backdrop rather
  than DF2's. DF1 is under **GPL-2.0**, inherited from The Force Engine; this
  tree is GPL v2 without "or later". Import in that direction is clean either
  way - identical wording needs no argument, and "or later" permits
  distribution under v2. The paragraph rather than a link, because the last
  cross-project link in this file dangled twice.

  **But licence is not the only question about somebody else's tree, and the
  other one is provenance.** DF2's own audit found 247 of its 540 files marked
  "inherits nothing from the OpenJKDF2 snapshot" and the rest derived from
  decompiling a retail binary. Before taking a FILE from either project, read
  its header and check which kind it is. Taking the SHAPE of a design is free
  in all cases and is usually what is actually wanted.

## No compatibility with retail saves, and none with existing mods

**Standing rule from the beginning of the project.** It is written down here on
4 September because it was not, and a rule that lives only in the owner's head is
one that gets asked about again - it was, and it cost a backlog row.

- **A save made by the retail executables is not ours to open.** We have replaced
  the renderer, the file system and the interface, and are about to replace
  ICARUS; a save is a snapshot of twenty-year-old structs, and reading one into
  the structs we have now is undefined behaviour wearing a loading screen.
- **A save made by THIS engine during development is a temporary artefact.**
  Nobody tracks it and nobody writes a migration for it.
- **Existing mods are not a target either.** The modern pipeline is the primary
  one, including for mods (AST-15); a mod is authored for us, not adapted to us.

What this permits, and it is a great deal:

- Enumerations may be RENUMBERED, not only appended to. `gclient_t` is written to
  a save as a whole struct, so `NPC_class`, `eFlags` and the weapon numbers sit
  in it as numbers - and that was the entire reason for the append-only rule.
  Without the promise, Outcast's enumerations can be brought to Academy's values
  wholesale, which is most of what made ARC-06 look expensive.
- `playerState_t` may change SHAPE - the saber array against the boolean, ARC-08.
- The AT-ST needs no save migration when it becomes a vehicle (ARC-10).

And one thing it obliges, which is the opposite of what it sounds like:
**`SavedGame::get_outcast_magic_value` still answers with retail's own magic**, so
a retail save is accepted and read into structs that have moved. Refusing
compatibility means refusing it LOUDLY. See SAV-02.

## The game is complete without the patch

**RENAMED 5 September, on the owner's word: it is the PATCH, not the pack.**
Only the word changed - every rule below is the one it was. The reason is that
"pack" says nothing about what the thing does, and three projects now share these
rules; "patch" says it plainly: our own layer of data, laid over retail, searched
first, replacing a retail file by name without touching it. Older documents and
backlog rows still say "pack" and mean this.

**Decision, 3 September.** There is an update patch - re-authored retail assets:
PBR maps, re-baked HDR lightmaps, higher-resolution skies, cleaned-up videos.
**It is the cherry, not the cake.**

- **The engine may never depend on a file that exists only in the patch.** An
  absent `override` is a normal installation, not a degraded one. This one was
  load-bearing and survived the 4 September amendment below - and then was
  amended itself, later the same day.

- **AMENDED 4 September, second amendment: the patch MAY BE REQUIRED, when the
  alternative is a crutch.** The owner's words: let our patch be mandatory if
  otherwise we have to prop things up.

  The line this draws is between ABSENCE and INVENTION, and it is not the same
  line as "with patch" against "without patch":

  - **Handling an absent file honestly is not a crutch.** A surface with no
    physical map beside it is lit plainly. That is PBR-52 - the data decides -
    and it stays. Nothing here licenses the engine to behave badly, or to stop
    explaining itself, when a file is simply not there.
  - **Inventing the missing data IS a crutch, and those go.** `r_genNormalMaps`
    fabricating a normal map from albedo brightness was one and is already gone.
    The `specularScale` substituted when a normal map is present and a physical
    one is not is another, and this amendment decides it: require both maps.
    A vehicle description conjured because the patch might not have one would be
    a third.
  - **The first question for a new asset is still `base/` or the patch**, and it
    is a better question than "what if the patch is missing". `base/` is ours,
    small and always present - the opening titles live there for exactly that
    reason (UI-12). Requiring the patch is not permission to stop asking.

  What it costs, said before it is enjoyed: the patch becomes part of the product.
  It has to be built, versioned, shipped and measured like everything else, and
  the supported installation becomes one configuration - both games, the
  converter run, our patch - rather than two that differ in what they contain.
  One tested configuration is the point; two, of which one is never run, was the
  problem.
- **AMENDED 4 September: retail is the BASELINE OF MEASUREMENT, not the target
  of quality.** It used to be both, and "good out of the box" was a line of
  engine work aimed at the retail data.

  What survives is the measuring. `retailpk3` is the only body of data this
  project has in a known, unchanging state: every number here - 3558 to 884 ms,
  600 MB of texture, every frame comparison - is taken against it, which is what
  makes the difference between two runs a statement about the engine. The patch
  is authored by us. Define quality against it and both sides of every A/B move
  at once, and the bench stops being able to answer anything. That is the same
  argument as "measure on the card, not on llvmpipe" and "measure against the
  pk3, not the flat copy", and each of those cost a day before it was written
  down.

  What goes is the aiming. Retail may LOOK like what retail data actually
  contains.

  **ONLY THE LOOK. Speed and correctness on retail are not demoted and never
  were.** Retail data must load as fast as the engine can make it load, and
  LOAD-08 - seamless transitions between maps - has to work on retail, because
  retail is what everybody has and what most people will play. Every hour of
  the loading line, 3558 ms down to 884, was spent on retail data and none of
  it is undone by this.

  It cuts the other way too, and sharply. A seamless transition holds the
  outgoing map's resident set while the incoming one is built, so the 600 MB of
  texture a retail map uploads is not a memory note any more - it is the number
  that decides whether the thing is possible at all. That RAISES the priority
  of LOAD-17, which had just been lowered on the argument that runtime
  compression only matters to retail. It does only matter to retail. Retail is
  where the constraint is.

- **PBR is where the data is, and nowhere else.** A surface is physically lit
  exactly when a normal map and a physical map are found beside its albedo. No
  guessing - see PBR-52. The suffix search stays, because "is there a file" is
  not a heuristic; what goes is `r_genNormalMaps`, which fabricates a normal map
  out of the albedo's brightness on the assumption that dark means deep. It is
  wrong wherever dark just means dark, and that is not fixable in general.

  Note that this does NOT collide with the first rule above. The engine still
  does not depend on a patch file; it renders the plain path when there is none.
- The FIRST of those - never depend on a patch file - decided the opening titles
  (UI-12): the Star Wars logo comes from OUR vector atlas and the crawl is OUR
  MSDF text, both in `base/`, so the new opening is what everybody gets. Said by
  number rather than as "the same rule", because there are three of them now and
  only one has that consequence.

The backlog marks the patch's own items - AST-07 through AST-12 - so that they do
not get mixed into the line above.

## Language

**All code and comments in Latin script only.** Cyrillic is for documentation.
Enforced by `tools/ci/check_ascii.py`.

Documentation in Russian. Commit messages and code comments in English.

Commit trailer is `Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>`.
**A `Claude-Session:` trailer is forbidden** - `tools/ci/check_commits.py`
fails the build on one.

## Working habits

- **Every request becomes a backlog row first**, in `DF3-Backlog.xlsx`, before
  any of it is done.
- **A FULL SWEEP RUNS ONLY WHEN THE USER ASKS FOR ONE.** Added 1 September, in
  his words: "полный прогон - только по моей команде. в остальных случаях
  работаем без него. я уже просто не вывожу количества времени, которое на это
  тратится."

  A sweep is an hour of wall clock and it had become the default ending of every
  piece of work - three were started in one afternoon, one of them died and left
  nothing, and the waiting was most of the session. So: build, run the single
  lane that covers the change, commit, bundle, and STOP. Say what is waiting for
  a sweep and carry on with the next thing.

  **The PUSH is not part of what waits.** Corrected by him the same day: "пушить
  можно, по моей команде только полные прогоны - пуш так же на тебе в рамках
  сессии." What costs an hour is the sweep, not the push, so the delivery still
  ends in main - it just gets there on the evidence of the lane that covers the
  change rather than on the evidence of a hundred.

- **A green series goes to main in the SAME session it went green.** Not
  "commit it" - deliver it: bundle to `F:\df_remake\temp\df3\`, apply it in his
  working tree, push. Only the SWEEP waits for him to ask, per the rule above.

  The old rule said only "commit each piece as soon as its lane is green", and
  it was obeyed to the letter while nine series piled up unpushed over two days,
  because pushing needs the user's machine and he was away. **It did not need
  him.** A sweep is started from here through Desktop Commander and WSL; that
  route was working the whole time and was not used.

  The cost of the gap is not delay, it is fragility: the sandbox repository dies
  with the container, so an undelivered series exists only as an mbox in the
  claude.ai project - one copy, in one place. Forty-one patches were lost that
  way on 31 August. **Never let the project hold the only copy of work.**

- **A COPY GOES TO HIS DISK AFTER EVERY COMMIT. IT DOES NOT WAIT FOR A GATE.**
  Added 6 September, when he asked "eight commits and you haven't pushed them?
  what if the sandbox rolls back right now?" - and the answer was that four of
  them existed nowhere else.

  These are two different obligations and this file used to blur them:

  - **The PUSH waits for evidence.** A commit reaches main on the strength of
    the lane that covers it. That is right and it stays.
  - **The COPY waits for nothing.** `git bundle create <base>..a1`, deliver it
    to `F:\df_remake\temp\df3\`, done - about a minute, and it needs no gate, no
    lane, and no opinion about whether the work is good. A bundle of commits
    that later turn out to be wrong costs nothing; a lost commit costs the
    session that made it.

  The rule above says "never let the PROJECT hold the only copy". That was read
  literally for a whole session while the SANDBOX held the only copy, which is
  the same failure in a different box. So, stated without a container in it:
  **at no moment should work exist in exactly one place.** After every commit,
  ask where the second copy is. If the answer is "nowhere", make one before
  doing anything else.

  `git bundle verify` it from the working tree, which has the base - verifying
  from a directory that lacks the prerequisite reports a failure that is about
  the directory, not the bundle.
- **A check that has not been seen to fail is not a check.** Every new check
  gets a mutation run that proves it can fail.

  **AND A MUTATION OF C++ MUST BE BUILT.** Added 5 September, after a mutation
  that proved nothing and read as if it had. `stage_smokescript` - and every
  other smoke stage - runs the bench against `$BUILD_ROOT/release` and does not
  build; only `release` builds. So `local.sh smokescript` after editing a `.cpp`
  tests the binary that was already there, passes, and prints `mutation exit 0`,
  which looks exactly like "the fix was not proved" and is in fact "nothing was
  mutated".

  The distinction is what the lane regenerates. Fixtures - `make_test_ibi.py`
  arguments, map props, cvars on the command line - are built inside the lane, so
  mutating `smoke_headless.sh` reaches the run with no build at all. Engine and
  game sources do not. **A source mutation runs as `local.sh release <lane>`.**

  It cost a crash fix its proof: the null dereference behind ARC-15 was put back,
  the lane went green, and the honest reading of that was "your diagnosis is
  wrong" - which sent a session looking for a second cause that did not exist.

  **AND A MUTATION PROVES THE THING THAT WAS MUTATED, AND NOTHING ELSE.** Added
  6 September, after a check went green with the code it guards deleted.

  Two ways that happens, both measured the same day:

  - **THE CODE MOVED AND THE PROOF DID NOT.** Gate c7 proved an arm of the
    head-up display check by mutating the REPORTER in cgame. True, and still
    true. Then the DECIDING moved into the game module - and the arm was
    treated as already proved, because it had been seen red once. It had been
    seen red about a different file. When the code behind a property moves,
    the mutation is repeated at the new place or the check is unproved there.

  - **THE DEFAULT WAS THE ANSWER.** `HUDMODE_FOOT` was 0, chosen so a zeroed
    player state would read as the most harmless mode. So deleting the line
    that assigns it changed nothing: the slot still read 0 and 0 still meant
    foot. `mutation B, jo lane exit 0 (MUST be non-zero)`. Fixed by making
    "nothing to show" the zero instead.

    The reusable half: **when picking which enumerator is zero, ask not only
    what is safest at run time but what becomes unprovable.** A default that
    coincides with the correct answer blinds every check that asserts the
    answer.

  **AND A MUTATION IS EVIDENCE ONLY IF THE BASELINE IS GREEN.** Added
  7 September, after three of them in one gate were read as proof and were
  not.

  `smokepatchstitch` was red as committed - the fixture made no crack the
  engine could close - and mutations O, P and Q were run against it anyway.
  All three "passed": each said the count came back nought, and each was
  right, because the count was nought before the mutation was applied.
  **Red against red prints the same sentence as red against green.**

  Q was the expensive one. It gives the two patches their own LoD group
  bounds and expects the stitching to stop, and it had been a no-op since the
  day it was written: it rewrote the wrong vector of `dsurface_t` - the
  fixture wrote the group bounds one vector late, so Q was changing
  `lightmapOrigin`, which the loader does not read for level of detail at
  all. Two gates were spent believing the group was proved.

  So: **a runner must refuse to draw a conclusion from a mutation whose
  baseline lane did not pass.** Not print it and let the reader notice - the
  reader was me, three times.
- **A wide bound needs a control in the same run.** `tools/ci/margins.py` ranks
  every bounded measurement by how far it sits from its bound, in widths of the
  bound. A wide slack is not a verdict: the `scene` lane sits at 71 and is
  healthy, because beside it is a pair that must be identical and reads 0 at a
  threshold of 1. A wide slack with NO such control beside it is where the dead
  checks were: an animation check that passed with the model gone (slack 40), a
  goggles gate that passed on a saturated box (slack 43). Both were found on the
  first green run of the ranking, and neither was ever red.
- **Do not stop to ask when the next task is known.** Work on.
- Working documents live in the claude.ai project, not in this repository.

- **THE JOURNAL LIVES IN THE COMMIT. The project keeps only what is live.**
  Adopted 7 September from DF1, on the owner's word - "давай сделаем так же" -
  when the shared project's knowledge base hit its ceiling.

  The store is 2 000 000 bytes for THREE lines at once, and on 7 September it
  stood at 1 968 071 of them: 98.4%, room for about four more documents of
  average size. What filled it was not findings, it was chronology. DF1 alone
  had 26 session-log files; this line had eight.

  So there are no session-log documents any more. **A commit message is the
  journal entry** - it is versioned, it is pushed, it costs the project
  nothing, and it sits next to the change it describes instead of a day's
  worth of unrelated ones. What stays in the project is the live surface: the
  state of the work and the measurements a future session would otherwise
  re-derive.

  **And the test for whether a document belongs in the project is not its age
  but its kind.** A LOG says what happened on a day and is worthless the next
  one. A MEASUREMENT says how big something actually is, and a RULE says what
  not to do; neither expires. Keep the second and third, and never write the
  first here again.

  **What that test does NOT license is deleting a log unread.** The eight
  removed on 7 September were read first, and the first one opened held four
  rules that existed nowhere else - including the measured fact that
  `project_read` never spills a document to disk, at 142 488, 113 030 and
  ~20 000 bytes alike, so there is no cheap way to pull one back out. Read,
  extract, then delete. The extract is `claude/DF3-Lessons-From-Session-Logs.md`.

  **`project_write` replaces a document whole**, and three lines share this
  store: read immediately before writing, and if `created_at` moved, merge
  rather than replace. Two documents were overwritten that way on 30 August.

## Where the code is

**EVERYTHING MOVED TO `F:\df_remake` ON 13 SEPTEMBER.** Said by the owner, and
the old names are gone rather than duplicated - `C:\Users\ofits\Downloads\jkx`
does not exist any more.

| what | where it is now | what it was |
|---|---|---|
| his working tree | `F:\df_remake\work\df3engine` | `C:\projects\jkx` |
| scripts, bundles, gates, logs | `F:\df_remake\temp\df3` | `Downloads\jkx` |
| retail of all five games | `F:\df_remake\retail\{df,ja,jk,jo,mots}` | `Downloads\jkx\retail` |
| game assets | `F:\df_remake\work\df3engine\data` | did not exist |

From WSL these are `/mnt/f/df_remake/...`; from the bridge's own Linux they are
under `~/mnt/df_remake/...`.

**THE WORKING TREE IS NOW WHERE THE PUSH COMES FROM.** The owner's words on 13
September: push from the working tree so that it is always current. It was a
consumer before - reflog nothing but `reset: moving to FETCH_HEAD` - and the
push went through a separate clone, `_push`. That clone still exists at
`F:\df_remake\temp\df3\_push` and is now BEHIND and pointed at the repository's
OLD name, `fathutt/jkx`; the working tree's origin is the right one,
`https://github.com/fathutt/df3engine.git`. Use the working tree.

**GAME ASSETS HAVE THEIR OWN REPOSITORY** - `https://github.com/fathutt/df3engine-assets.git`,
made by the owner on 13 September (AST-22). Its working copy is `data/` inside
the engine checkout, which the engine's `.gitignore` anchors and skips. Measured
the day it appeared: 20426 files, 4.14 GB of retail. Nothing about `data/` is
ever committed to the engine repository, and the rule above it does not change:
engine data in the tree, game assets in `data/`.

**AND THAT REPOSITORY HOLDS ONLY THE TEXT - 8.3 MB of 4.14 GB.** Decided by
the owner the same day, after the sizes were measured. Tracked: scripts,
shaders, effects, ROFF paths, string tables, audio environments - 3711 files,
largest 0.2 MB. Ignored by name at every depth: `video/ textures/ music/
sound/ maps/ models/ gfx/`.

**So most of the assets are versioned NOWHERE, and that has to be said out
loud** rather than discovered by somebody asking why their texture has no
history. A changed texture, map or model exists in one place, on his disk. If
a change to one of those has to be reversible, the copy is made by hand before
it is made.

Part of it was not a choice at all: **seven files already exceed 100 MB** -
`jk07.mov` is 218 - and 100 MB is GitHub's HARD per-file limit, not a
guideline. Twenty more are over 50 MB and a single push is capped at 2 GB.
`video/` could not have gone in under any decision.

The ignore rules carry **no leading slash on purpose**. `_ja/` is temporary -
the second game's assets, waiting to be merged with the first - and it repeats
the same names inside. `/models/` would catch only the top level; `models/`
catches every depth and survives `_ja` going away.

**554 of the 759 loose scripts in `temp/df3` still name the old
`/mnt/c/Users/ofits/Downloads/jkx` path** and will fail on it. The repository
itself is clean - this file was the only tracked place that named it - and so is
the rig tree. Most of those scripts are one-off run scripts from finished work;
fix the one in front of you when it breaks, and do not mass-rewrite them.

The measurement rig is `/root/jkx` in the **Ubuntu-24.04** distro, and the
distro matters: `wsl.exe` without `-d` lands in Ubuntu-20.04, where there is
also a `/root/jkx` and it is a different, older tree with a different remote.
Half an hour went on that. `wsl.exe -d Ubuntu-24.04`, always.

The sandbox builds `/home/claude/df3` into `/tmp/df3-local`. On his machine the
build root is `/root/jkx-build`, set with `DF3_LOCAL_BUILD_ROOT`, and **not**
`/tmp` - see below.

Pushing from the sandbox is blocked by the git proxy, and since the repository
went private `git fetch` fails there too, so `origin/main` in the sandbox is
whatever it was last told. Measured again 13 September: `origin` there is a
bundle FILE, and the GitHub remote answers
`403: not in this session's authorized repository set`.

The route that works, and it is four commands:

```
# in the sandbox
git bundle create <name>.bundle origin/main..a1
# deliver it to F:\df_remake\temp\df3\, then on Windows:
cd /d F:\df_remake\work\df3engine
git fetch F:\df_remake\temp\df3\<name>.bundle a1:a1-in
git merge --ff-only a1-in
git push origin main
git branch -D a1-in
```

`git push` from Windows, where the credential lives: Windows git authenticates
silently, WSL git has no credential helper at all and cannot push. Success is
`git status -sb` with NO `[ahead N]` (CI-19). Afterwards tell the sandbox what
landed - `git update-ref refs/remotes/origin/main <sha>` - or the next bundle is
built on a base that is no longer true.

Then refresh `F:\df_remake\temp\df3\df3-full.bundle` with
`git bundle create F:\df_remake\temp\df3\df3-full.bundle --all` from the working
tree, because the sandbox is reset without warning and that bundle is how it
comes back. 21.9 MB on 13 September.

**AND GIT WRITES DO NOT WORK OVER THE BRIDGE'S OWN SHELL.** `device_bash` cannot
unlink, and git's every write is a lock file it has to remove: a `merge` there
prints "Updating files: 100%", fails on `.git/index.lock`, and leaves HEAD where
it was with the new files sitting untracked in the tree. It cost a cleanup.
Read with `device_bash`; write with Windows git through Desktop Commander.

## /tmp on his machine is not storage

**The WSL distro shuts down when nothing is running in it, and Ubuntu clears
`/tmp` on boot.** So `/tmp/df3-local` - every build tree AND the shared
dependency clones - is gone by the next script, and every build starts cold.

Measured 3 September: `release` took 1308 s and then FAILED, because
FetchContent went back to github for Vulkan-Headers and got `GnuTLS recv error
(-9)` three times running. Nothing in that lane had anything to do with the
network. The `windows` lane that passed behind it, 672 s, was not on disk twenty
minutes later.

With `DF3_LOCAL_BUILD_ROOT=/root/jkx-build` the same `windows` lane is 97 s and
the dependency clones happen once ever. Every run script on his machine sets it.
Keep the keepalive too - the shutdown is what starts all of this.

PowerShell mangles `&`, nested quotes and `\r`. Write a `.sh` file and run that.
