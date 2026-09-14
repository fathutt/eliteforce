#!/usr/bin/env python3
"""Trampolines that pass the engine fewer arguments than the engine reads.

The game modules talk to the engine through ONE VARIADIC FUNCTION:

    static intptr_t (QDECL *Q_syscall)( intptr_t arg, ... );

Every call is Q_syscall( CG_SOMETHING, ...whatever this one needs... ), and the
engine's other end picks the arguments back out by position with VMA(n). There
is no prototype for any individual syscall, so nothing - not the compiler, not
the linker, not any warning - checks that the two ends agree on HOW MANY there
are. A trampoline that passes three where the engine reads five makes the
engine read varargs slots that were never written, and then use whatever was in
them. That is the check this file performs, and it is the only thing performing
it.

HOW. For each `case CG_X:` in code/client/cl_cgame.cpp, the highest VMA(n) or
VMF(n) in that block is what the engine reads. For each Q_syscall( CG_X, ... )
in a game's cg_syscalls.cpp, the number of top-level commas after the id is
what the game passes. Fewer passed than read is a finding. More passed than
read is not: extra arguments are simply ignored, which is how several of these
were left when a syscall lost a parameter.

WHAT IT WILL NOT CATCH, so a clean run is not read as more than it is: the
TYPES at each position (the engine casts whatever it finds), a mismatch in a
syscall dispatched somewhere other than cl_cgame.cpp, and any case where the
argument count is computed rather than written out.

    python3 tools/verify/scan_syscall_arity.py

Exit 1 when anything is found.
"""
import re
import sys


def engine_reads(path='code/client/cl_cgame.cpp'):
    """case CG_X: -> highest VMA(n)/VMF(n) in that block."""
    s = re.sub(r'//[^\n]*', '', open(path, errors='replace').read())
    out = {}
    parts = re.split(r'\bcase\s+(CG_\w+)\s*:', s)
    for i in range(1, len(parts), 2):
        body = parts[i + 1].split('case ')[0]
        vmas = [int(m.group(1)) for m in re.finditer(r'VM[AF]\s*\(\s*(\d+)\s*\)', body)]
        out[parts[i]] = max(vmas) if vmas else 0
    return out


def passed(rest):
    """Top-level commas after the syscall id."""
    depth = n = 0
    for ch in rest:
        if ch in '(<[':
            depth += 1
        elif ch in ')>]':
            depth -= 1
        elif ch == ',' and depth == 0:
            n += 1
    return n


def main():
    eng = engine_reads()
    found = 0
    for game in ('jo', 'ja'):
        p = 'games/%s/cgame/cg_syscalls.cpp' % game
        t = re.sub(r'//[^\n]*', '', open(p, errors='replace').read())
        for m in re.finditer(r'Q_syscall\s*\(\s*(CG_\w+)\s*((?:,[^;]*?)?)\)\s*;', t):
            sid = m.group(1)
            if sid not in eng:
                continue
            n, e = passed(m.group(2)), eng[sid]
            if n < e:
                found += 1
                line = t[:m.start()].count('\n') + 1
                print('%s:%d  %s passes %d, engine reads %d'
                      % (p, line, sid, n, e))
    print('--- syscalls passing fewer arguments than the engine reads: %d ---' % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
