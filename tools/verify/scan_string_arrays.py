#!/usr/bin/env python3
"""Arrays of string literals that are not const.

WHY. A string literal in C++ is const. An array of char* initialised from
literals therefore hands out writable pointers to memory that is not writable.
Nothing goes wrong until somebody takes one of those pointers up on the offer,
and then it is a segfault in a read-only section with a stack that points at
whoever wrote through it rather than at whoever declared it. The retail sources
are full of these because in C, and in C++ before it was tightened, the
declaration was legal.

WHY A SCANNER AND NOT A GREP. The first of these was found by accident, while
reading the file for another reason. One find by luck says nothing about how
many there are; a scan does. On the tree of 13 September 2026 the scan found
seven that the accident had missed, all of them in src/game/jo, and Academy had
already spelled four of the same arrays const - so the divergence was one game
lagging the other rather than a decision either had made.

THE TWO SHAPES, and why the second one matters more than it looks.

  1. The definition:   char *Names[N] = { "a", "b" };
  2. The declaration:  extern char *Names[N];

Constifying (1) and forgetting (2) does NOT fail to build and does NOT fail to
link. A global at namespace scope carries no type in its symbol, so the two
translation units disagree in silence; measured, not assumed - g++ 13 links
`const char *Names[3]` against `extern char *Names[3]` without a word. That is
an ODR violation that will read correctly for years and then not. So both
shapes are scanned, and a run that is clean on (1) and dirty on (2) is a
half-finished job, not a near-miss.

WHAT THIS DOES NOT CATCH, stated so nobody reads a clean run as more than it
is: single pointers (char *s = "x"), two-dimensional forms (char names[][16]),
struct members, function parameters, and anything a macro assembles. It is a
sieve with a known mesh, not a proof.

    python3 tools/verify/scan_string_arrays.py [roots...]

Exit is 1 when anything is found, so it can be wired to a gate later.
"""
import re
import os
import sys

# char *x[...] = ... - the definition. "static" and any amount of whitespace or
# tabs between the parts, because the retail sources use tabs for alignment.
RX_DEF = re.compile(r'^[ \t]*(?:static[ \t]+)?char[ \t]*\*[ \t]*(\w+)[ \t]*\[[^\]]*\][ \t]*=', re.M)
# extern char *x[...]; - the declaration, no initialiser.
RX_EXT = re.compile(r'^[ \t]*extern[ \t]+char[ \t]*\*[ \t]*(\w+)[ \t]*\[[^\]]*\][ \t]*;', re.M)

EXTS = ('.cpp', '.h', '.c', '.hpp')


def scan(roots):
    defs, exts = [], []
    for root in roots:
        for dirpath, _, names in os.walk(root):
            for n in sorted(names):
                if not n.endswith(EXTS):
                    continue
                p = os.path.join(dirpath, n)
                try:
                    with open(p, encoding='utf-8', errors='replace') as f:
                        s = f.read()
                except OSError:
                    continue
                for m in RX_DEF.finditer(s):
                    # Only if the initialiser is actually string literals. An
                    # array of char* filled at runtime is a different animal
                    # and constifying it would be wrong.
                    tail = s[m.end():m.end() + 400]
                    if '"' not in tail.split('}')[0]:
                        continue
                    defs.append((p, s[:m.start()].count('\n') + 1, m.group(1)))
                for m in RX_EXT.finditer(s):
                    exts.append((p, s[:m.start()].count('\n') + 1, m.group(1)))
    return defs, exts


def main():
    roots = sys.argv[1:] or ['src']   # REPO-01: was code, games, shared
    roots = [r for r in roots if os.path.isdir(r)]
    if not roots:
        print('no roots to scan', file=sys.stderr)
        return 2

    defs, exts = scan(roots)
    for title, hits in (('definitions', defs), ('declarations', exts)):
        print('--- %s ---' % title)
        for p, line, name in sorted(hits):
            print('%s:%d  %s' % (p, line, name))
        if not hits:
            print('(none)')
    print('--- total: %d' % (len(defs) + len(exts)))
    return 1 if (defs or exts) else 0


if __name__ == '__main__':
    sys.exit(main())
