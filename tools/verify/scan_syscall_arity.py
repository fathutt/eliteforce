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

HOW. For each `case CG_X:` in the DISPATCHER in src/client/cl_cgame.cpp, the
highest VMA(n) or VMF(n) in that block is what the engine reads. For each
Q_syscall( CG_X, ... ) in a game's cg_syscalls.cpp, the number of top-level
commas after the id is what the game passes. Fewer passed than read is a
finding. More passed than read is not: extra arguments are simply ignored,
which is how several of these were left when a syscall lost a parameter.

TWO THINGS THE FIRST VERSION OF THIS FILE GOT WRONG, both found by measuring it
rather than by it failing - it had reported one real fault and looked fine.

  * It split the WHOLE FILE on `case CG_X:`. cl_cgame.cpp has 149 of those and
    only 121 are in the dispatcher; the other 28 are a table that turns a
    syscall id into a name for tracing, `case CG_X: return "some name";`. Those
    read no arguments at all, so any syscall appearing ONLY there was recorded
    as reading zero - a blind spot in one direction and noise in the other.
    The dispatcher's body is located first now, and nothing outside it counts.

  * It gave every case its own block, so in a FALL-THROUGH GROUP - several case
    labels stacked above one body - all but the last were recorded as reading
    nothing. There are two such groups here, and one of them is real:
    CG_SP_GETSTRINGTEXTSTRING falls through to CG_SP_GETSTRINGTEXT, whose body
    reads arguments. A game passing that one too few would have gone unseen.
    The body is now propagated to every label above it.

WHAT IT STILL WILL NOT CATCH, so a clean run is not read as more than it is:
the TYPES at each position (scan_syscall_floats.py covers the float half of
that), a mismatch in a syscall dispatched somewhere other than cl_cgame.cpp,
and any call whose argument count is computed rather than written out.

    python3 tools/verify/scan_syscall_arity.py

Exit 1 when anything is found.
"""
import os
import re
import sys


def engine_reads(path='src/client/cl_cgame.cpp'):
    """case CG_X: -> highest VMA(n)/VMF(n) the engine reads for it.

    Only the dispatcher counts, and a fall-through group shares one body.
    """
    s = re.sub(r'//[^\n]*', '', open(path, errors='replace').read())
    m = re.search(r'\bCL_CgameSystemCalls\s*\([^)]*\)\s*\{', s)
    if m:
        s = s[m.end():]
    out = {}
    pending = []
    parts = re.split(r'\bcase\s+(CG_\w+)\s*:', s)
    for i in range(1, len(parts), 2):
        name = parts[i]
        body = parts[i + 1]
        if not body.strip():
            pending.append(name)        # a bare label above the next one
            continue
        body = body.split('case ')[0]
        vmas = [int(x.group(1)) for x in re.finditer(r'VM[AF]\s*\(\s*(\d+)\s*\)', body)]
        n = max(vmas) if vmas else 0
        for label in pending + [name]:
            out[label] = n
        pending = []
    for label in pending:
        out[label] = 0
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



def game_source(game, name):
    """This game's copy of a source file, or the shared one if it has moved.

    A file merged into src/game/common is invisible to a tool that spells the
    per-game path, and the compiler cannot see the breakage because a tool is
    not compiled. cg_syscalls.cpp moved on 14 September and these two scans
    stopped running at all - they are in no lane, so nothing said so. Checked
    now by tools/ci/check_tool_paths.py.
    """
    per_game = os.path.join('src', 'game', game, name)
    if os.path.exists(per_game):
        return per_game
    return os.path.join('src', 'game', 'common', name)


def main():
    eng = engine_reads()
    found = 0
    for game in ('jo', 'ja'):
        p = game_source(game, 'cgame/cg_syscalls.cpp')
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
