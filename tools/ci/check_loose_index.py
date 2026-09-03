#!/usr/bin/env python3
"""Every file this engine creates gets put into the loose-file index - LOAD-06.

WHY THIS FILE EXISTS.

The index lets a directory search path answer "that name is not here" without
calling fopen, which is 720 ms of a 3648 ms retail load on Windows. It is only
safe because of one asymmetry:

    a name in the index that is NOT on disk   costs one failing open, which is
                                              exactly what happened before.
    a name on disk that is NOT in the index   is a file the engine cannot see.

The second one is the bad kind, and it does not announce itself: the file is
simply not found, the caller takes its "not there" branch, and a texture is
missing or a config does not run. So the contract is that the index is a
SUPERSET of what is on disk, and the only way to break it is to create a file
without telling it.

Deletion needs no hook at all - a stale entry is the harmless direction.

WHAT THIS CHECKS. In code/qcommon/files.cpp, every fopen for writing and every
rename must have FS_LooseRemember near it. That is syntactic and it is meant to
be: the point is that a NEW writer cannot be added without either calling it or
tripping this.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
TARGET = ROOT / "code" / "qcommon" / "files.cpp"

# fopen with a mode that can create a file. "rb" and "r" cannot.
WRITE_OPEN = re.compile(r'\bfopen\s*\([^;]*"[waWA][^"]*"\s*\)')

# and the rename family, which makes a name exist that did not
RENAME = re.compile(r'\b(MoveFileExA?|rename)\s*\(')

# FS_LooseRemember takes a qpath; FS_LooseRememberOSPath recovers one from an
# absolute path, for the single writer that has no qpath to hand.
REMEMBER = re.compile(r"\bFS_LooseRemember(?:OSPath)?\s*\(")

# The bookkeeping has to be in the SAME FUNCTION as the writer.
#
# A line window was the first version of this and it was too weak: a new writer
# added just above FS_Rename passed, because FS_Rename's own FS_LooseRemember
# was twenty lines below it. Three mutations walked straight through. Function
# extents are what the rule actually means.


def strip_comments(text):
	"""Code without its comments. Strings are LEFT IN: the mode a file is
	opened in - "wb", "ab" - is a string literal, and it is the whole tell."""
	out = []
	i = 0
	n = len(text)
	while i < n:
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
		if text[i] in '"\'':
			quote = text[i]
			out.append(quote)
			i += 1
			while i < n:
				out.append(text[i])
				if text[i] == "\\":
					i += 1
					if i < n:
						out.append(text[i])
						i += 1
					continue
				if text[i] == quote:
					i += 1
					break
				i += 1
			continue
		out.append(text[i])
		i += 1
	return "".join(out)


def strip_noise(text):
	"""Braces inside strings, chars and comments are not braces."""
	out = []
	i = 0
	n = len(text)
	while i < n:
		c = text[i]
		if c in '"\'':
			quote = c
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


def function_extents(clean_lines):
	"""(first, last) line indices of every top-level braced body."""
	spans = []
	depth = 0
	start = None
	for i, line in enumerate(clean_lines):
		opens = line.count("{")
		closes = line.count("}")
		if depth == 0 and opens > 0:
			start = i
		depth += opens - closes
		if depth <= 0:
			if start is not None:
				spans.append((start, i))
			start = None
			depth = 0
	return spans


def main():
	if not TARGET.is_file():
		print("no %s" % TARGET, file=sys.stderr)
		return 2

	text = TARGET.read_text(encoding="utf-8", errors="replace")
	lines = text.split("\n")
	code = strip_comments(text).split("\n")
	spans = function_extents(strip_noise(text).split("\n"))

	def enclosing(i):
		for first, last in spans:
			if first <= i <= last:
				return first, last
		return i, i

	bad = []
	writers = 0

	for i, line in enumerate(code):
		kind = None
		if WRITE_OPEN.search(line):
			kind = "an fopen for writing"
		elif RENAME.search(line):
			kind = "a rename"
		if kind is None:
			continue

		writers += 1
		first, last = enclosing(i)
		if not any(REMEMBER.search(code[j]) for j in range(first, last + 1)):
			bad.append((i + 1, kind, lines[i].strip()))

	if bad:
		print("a file is created here and the loose-file index is not told:",
		      file=sys.stderr)
		for number, kind, body in bad:
			print("  files.cpp:%d: %s" % (number, kind), file=sys.stderr)
			print("      %s" % body, file=sys.stderr)
		print("", file=sys.stderr)
		print("Call FS_LooseRemember(<the qpath>) in the same function, or "
		      "FS_LooseRememberOSPath(<the absolute path>) where there is no "
		      "qpath. The index has to be a SUPERSET of what is on disk: a name "
		      "too many costs one failing open, a name missing is a file the "
		      "engine cannot see. See the note above directory_t in files.cpp.",
		      file=sys.stderr)
		return 1

	print("checked %d place(s) in files.cpp that create a file, in %d function "
	      "bod(ies)" % (writers, len(spans)))
	print("OK: each one tells the loose-file index, in its own function")
	return 0


if __name__ == "__main__":
	sys.exit(main())
