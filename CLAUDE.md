# Rules that have to be read before anything is done

This file is short on purpose. It holds only the things that have gone wrong
more than once, and only the ones where being told afterwards is too late.
Everything with room to breathe lives in the working documents in the
claude.ai project; this is the part that has to be in front of the eye.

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
wsl -d Ubuntu-24.04 bash /mnt/c/Users/ofits/Downloads/jkx/sweep_wsl.sh
```

It picks its own number of shards, and it writes the log back to
`Downloads\jkx\sweep.log`, which is readable from here without going into WSL.
The sandbox keeps the single lanes.

## Disk

**Free space on C: must not go below 70 GB.** Check before writing something
large, not after.

Core dumps are the biggest single source - one is the whole working set of a
crashed process, and the retail crash hunt produces them by the handful. They
stay off (`Downloads\jkx\nodumps.sh`). If a stack is needed, ask for them to be
turned on for one run and then off again.

Deleting on the user's machine is not possible from here - `device_bash` has no
`rm`. Move unwanted files into a `_to_delete/` folder inside the same mounted
folder and say what is in it.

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

- **Retail assets, in any form.** They are for local diagnosis only. Looking is
  allowed; copying into the tree is not.
- **id Tech 5 code, dhewm3, Doom 3 BFG.** GPLv3 against our GPLv2-without-"or
  later". Read for ideas, never copy. Quake3e and SomaZ/OpenJK are GPLv2 and
  safe. Jolt, RmlUi, lunasvg, plutovg are MIT; SDL3 is zlib; all compatible.
  Apache-2.0 is not, except Vulkan-Headers, which is `Apache-2.0 OR MIT`.
  HBAO+ is proprietary - not one line.
- **DFX is compatible in both directions** - both trees are GPL v2 without "or
  later". Code may move freely. See `claude/DFX-JKX-Reuse.md` §0.1.

## Language

**All code and comments in Latin script only.** Cyrillic is for documentation.
Enforced by `tools/ci/check_ascii.py`.

Documentation in Russian. Commit messages and code comments in English.

Commit trailer is `Co-Authored-By: Claude Opus 5 <noreply@anthropic.com>`.
**A `Claude-Session:` trailer is forbidden** - `tools/ci/check_commits.py`
fails the build on one.

## Working habits

- **Every request becomes a backlog row first**, in `JKX-Backlog.xlsx`, before
  any of it is done.
- **Commit each piece as soon as its lane is green.** Do not accumulate.
- **A check that has not been seen to fail is not a check.** Every new check
  gets a mutation run that proves it can fail.
- **Do not stop to ask when the next task is known.** Work on.
- Working documents live in the claude.ai project, not in this repository.

## Where the code is

`C:\projects\jkx` is the user's own working copy and he pushes to GitHub from
it. **Do not edit it.** The sandbox builds in `/home/claude/jkx` to
`/tmp/jkx-local/release`; his WSL builds `/root/jkx` to `/root/jkxbuild/release`.

Pushing from the sandbox is blocked by the git proxy. The route is: commit
locally, `git format-patch`, deliver the mbox to `Downloads\jkx\`, and he runs
`shieldcommit.sh`, which does `git am` and pushes.

PowerShell mangles `&`, nested quotes and `\r`. Write a `.sh` file and run that.
