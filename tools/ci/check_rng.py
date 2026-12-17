#!/usr/bin/env python3
"""The engine does not draw from the C library's random generator - DET-01."""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]

# All of src/ (engine + src/game, DET-01 + DET-08).
TREES = ("src",)
EXCLUDE = ()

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
		print("libc rand()/srand()/RAND_MAX is banned across src/ (DET-01 + DET-08):",
		      file=sys.stderr)
		for path, number, line in hits:
			print("  %s:%d: %s" % (path, number, line), file=sys.stderr)
		print("", file=sys.stderr)
		print(REMEDY, file=sys.stderr)
		return 1

	if files == 0:
		# REPO-01: on the moved tree this read no file and passed.
		print("check_rng: no source found, so this check is looking at "
		      "the wrong tree", file=sys.stderr)
		return 2
	print("checked %d source file(s) for rand(), srand() and RAND_MAX" % files)
	print("OK: all random numbers come from Q_irand/Q_flrand/Q_random")
	return 0


if __name__ == "__main__":
	sys.exit(main())
