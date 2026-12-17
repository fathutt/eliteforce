#!/usr/bin/env python3
"""Arrays of string literals that are not const."""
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
