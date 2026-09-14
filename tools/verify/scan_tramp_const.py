#!/usr/bin/env python3
"""Trampolines that drop a const the engine declares.

WHY THIS IS NOT THE COMPILER'S JOB. The cgame reaches the engine through
NUMBERED SYSCALLS - cgi_S_StartSound's whole body is
Q_syscall( CG_S_STARTSOUND, ... ) - so nothing makes the two signatures agree.
Not the compiler, not the linker. The correspondence is by name only, and when
a trampoline drops a const the engine declares, everyone calling the trampoline
is told the engine may write through their buffer when it has promised not to.

WHY THE OBVIOUS COMPARISON DOES NOT WORK. The two signatures differ in more
than const: parameter NAMES differ (entityNum vs entnum) and so do some TYPES
through typedefs (int entchannel vs soundChannel_t entchannel). Comparing the
whole parameter list "apart from const" therefore finds nothing - measured, on
the tree that demonstrably had the fault. So this compares POSITIONALLY and
asks one question per parameter: does the engine say const here and the
trampoline not? Nothing else about the parameter is examined.

    python3 tools/verify/scan_tramp_const.py

Exit 1 when anything is found.
"""
import re, glob, sys

def split_params(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '<(': depth += 1
        elif ch in '>)': depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur); cur = ''
        else:
            cur += ch
    if cur.strip(): out.append(cur)
    return [p.strip() for p in out]

def decls(paths):
    out = {}
    for p in paths:
        if 'third_party' in p: continue
        try: s = open(p, errors='replace').read()
        except OSError: continue
        s = re.sub(r'//[^\n]*', '', s)
        for m in re.finditer(r'^\s*(?:extern\s+)?[\w:]+[\s\*&]+(\w+)\s*\(([^;{)]*)\)\s*[;{]', s, re.M):
            out.setdefault(m.group(1), set()).add((p, ' '.join(m.group(2).split())))
    return out

seen = set()
eng = decls(glob.glob('code/**/*.h', recursive=True) + glob.glob('shared/**/*.h', recursive=True))
found = 0
for game in ('jo', 'ja'):
    src = (glob.glob('games/%s/cgame/*.h' % game) + glob.glob('games/%s/cgame/cg_syscalls.cpp' % game)
           + glob.glob('games/%s/game/*.h' % game))
    for name, sigs in sorted(decls(src).items()):
        if not name.startswith(('cgi_', 'gi_')): continue
        base = name.split('_', 1)[1]
        if base not in eng: continue
        for _, a in sigs:
            for ef, b in eng[base]:
                pa, pb = split_params(a), split_params(b)
                if len(pa) != len(pb): continue
                weak = [i for i, (x, y) in enumerate(zip(pa, pb))
                        if 'const' in y and 'const' not in x]
                if not weak: continue
                for i in weak:
                    key = (game, name, base, i, pa[i], pb[i])
                    if key in seen: continue
                    seen.add(key)
                    found += 1
                    print('%s  %s  stands for %s  (%s)' % (game, name, base, ef))
                    print('     parameter %d  trampoline: %-34s engine: %s' % (i + 1, pa[i], pb[i]))
print('--- trampolines dropping a const the engine declares: %d ---' % found)
sys.exit(1 if found else 0)
