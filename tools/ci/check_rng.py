#!/usr/bin/env python3
"""The engine does not draw from the C library's random generator - DET-01.

WHY THIS FILE EXISTS.

rand() and srand() work on ONE generator per process. The game modules are
shared libraries loaded into the engine's process, and they draw from it
constantly - which way a Seeker dodges, which spawn point a client gets, which
of four footstep sounds plays. That generator is theirs.

The engine was writing to it anyway, in three places, and one of them was
deliberate:

    tr_noise.cpp        srand( 1001 ) then srand( com_frameTime )
    tr_WorldEffects.cpp srand( Sys_Milliseconds2() ), and rand() per snowflake
    snd_music.cpp       rand() to pick a music entry

So building the noise table moved the AI's dice, and a map with weather in it
reseeded them from the wall clock. Nothing crashed and nothing looked wrong;
what was lost is the ability to say "run that again" about anything at all.

The engine has its own generator - Q_flrand, Q_irand, and Q_random for a caller
that wants a stream of its own - and src/core/q_math.cpp is compiled
separately into the engine and into each game module, so those are separate
streams by construction.

WHAT IS AND IS NOT COVERED. The engine tree (src/ minus src/game/) is covered
here. In src/game/, InitGame seeds the module's own Q_irand/Q_flrand generator
with Rand_Init(randomSeed) (DET-07), while cgame keeps its isolated CG_irand /
CG_flrand stream seeded by CG_SeedRandom (DET-04). src/game/ is excluded here
only until its remaining legacy libc rand()/srand() calls are migrated in DET-08.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# The engine. src/game is deliberately absent - see the note above.
# REPO-01: code/ and shared/ became src/ minus src/game.
TREES = ("src",)
EXCLUDE = ("src/game",)

SUFFIXES = {".c", ".cpp", ".h", ".hpp"}

# \b before RAND_MAX so that QRAND_MAX - our own limit, in q_math.h - is not a
# hit: there is no word boundary between the Q and the R.
BANNED = re.compile(r"(?<![\w:.>])(s?rand)\s*\(|\bRAND_MAX\b")

# What to say instead, once, rather than at every hit.
REMEDY = (
	"Use the engine's own generator: Q_flrand(min,max) for a float, "
	"Q_irand(min,max) for an integer, or Q_random(&seed) when the caller wants "
	"a stream of its own that nothing else can move."
)


def strip_comments(text):
	"""Comments are not code. A line that only MENTIONS rand() - and there is
	one, in tr_world.cpp, commented out with a note about not knowing which
	surface to use - is not the engine drawing a number."""
	out = []
	i = 0
	n = len(text)
	while i < n:
		c = text[i]
		if c == '"' or c == "'":
			quote = c
			out.append(" ")
			i += 1
			while i < n:
				if text[i] == "\\":
					i += 2
					continue
				if text[i] == quote:
					i += 1
					break
				if text[i] == "\n":
					out.append("\n")
				i += 1
			continue
		if text.startswith("//", i):
			while i < n and text[i] != "\n":
				i += 1
			continue
		if text.startswith("/*", i):
			end = text.find("*/", i + 2)
			block = text[i:end if end >= 0 else n]
			out.append("\n" * block.count("\n"))
			i = (end + 2) if end >= 0 else n
			continue
		out.append(c)
		i += 1
	return "".join(out)


def main():
	files = 0
	hits = []
	for tree in TREES:
		base = ROOT / tree
		if not base.is_dir():
			print("no such tree: %s" % base, file=sys.stderr)
			return 2
		for path in sorted(base.rglob("*")):
			if path.suffix.lower() not in SUFFIXES or not path.is_file():
				continue
			if path.relative_to(ROOT).as_posix().startswith(EXCLUDE):
				continue
			files += 1
			text = strip_comments(path.read_text(encoding="utf-8", errors="replace"))
			for number, line in enumerate(text.split("\n"), 1):
				if BANNED.search(line):
					hits.append((path.relative_to(ROOT), number, line.strip()))

	if hits:
		print("the engine is drawing from the C library's random generator, "
		      "which belongs to the game modules:", file=sys.stderr)
		for path, number, line in hits:
			print("  %s:%d: %s" % (path, number, line), file=sys.stderr)
		print("", file=sys.stderr)
		print(REMEDY, file=sys.stderr)
		return 1

	if files == 0:
		# REPO-01: on the moved tree this read no file and passed.
		print("check_rng: no engine source found, so this check is looking at "
		      "the wrong tree", file=sys.stderr)
		return 2
	print("checked %d engine file(s) for rand(), srand() and RAND_MAX" % files)
	print("OK: the engine's random numbers are its own")
	return 0


if __name__ == "__main__":
	sys.exit(main())
