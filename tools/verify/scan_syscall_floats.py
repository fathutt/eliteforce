#!/usr/bin/env python3
"""Floats crossing the syscall boundary without the bit-pattern convention.

Everything the game sends the engine goes through one variadic function, whose
arguments are intptr_t. A float cannot ride in one: passed raw through varargs
it is promoted to double and lands somewhere the engine is not looking. So the
two ends share a convention that nothing enforces -

    game    Q_syscall( CG_R_SETRANGEFOG, PASSFLOAT(range) );   // float bits -> int
    engine  case CG_R_SETRANGEFOG: re.SetRangeFog( VMF(1) );   // int -> float bits

PASSFLOAT and VMF are two halves of one agreement, written in different modules,
with no prototype between them. Get it wrong in either direction and nothing
warns: the value simply arrives as nonsense, which in a renderer looks like a
misdrawn frame rather than a crash. That is what this checks, both ways:

  * the engine reads VMF(n) and the game did not wrap argument n in PASSFLOAT
  * the game wrapped argument n in PASSFLOAT and the engine reads it as a
    plain args[n] or as a VMA(n) pointer

WHAT IT DOES NOT CHECK: whether the C++ type at a position is otherwise right
(an int passed where a handle is read looks identical here), syscalls
dispatched outside cl_cgame.cpp, and any call whose arguments are assembled
rather than written out.

    python3 tools/verify/scan_syscall_floats.py

Exit 1 when anything is found.
"""
import re
import sys


def split_args(rest):
    """Arguments after the syscall id, 1-based when enumerated.

    THE LEADING COMMA IS THE WHOLE TRICK. The captured text begins with the
    comma that separates the id from the first argument, so splitting it
    directly yields an empty first element and shifts every index by one. The
    first draft of this file did exactly that and reported 36 faults in a tree
    that has none.
    """
    rest = rest.lstrip()
    if rest.startswith(','):
        rest = rest[1:]
    out, depth, cur = [], 0, ''
    for ch in rest:
        if ch in '(<[':
            depth += 1
        elif ch in ')>]':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur); cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [a.strip() for a in out]


def engine_kinds(path='code/client/cl_cgame.cpp'):
    """case CG_X: -> {position: 'F' float bits | 'A' pointer | 'i' plain int}

    TWO THINGS THIS HAS TO GET RIGHT, both of which the first version did not,
    and both of which cost scan_syscall_arity.py a real blind spot before
    e6faf18 fixed them there.

    Only the DISPATCHER counts. cl_cgame.cpp also holds a table that turns a
    syscall id into a name for tracing - `case CG_X: return "some name";` -
    which reads no arguments at all.

    A FALL-THROUGH GROUP shares one body. CG_SP_GETSTRINGTEXTSTRING falls
    through to CG_SP_GETSTRINGTEXT; without propagating the body upwards the
    first of the two is recorded as reading nothing, and a PASSFLOAT misused at
    one of its positions would have been invisible here. Measured: that is the
    one and only id whose read-map this correction changes.
    """
    s = re.sub(r'//[^\n]*', '', open(path, errors='replace').read())
    m = re.search(r'\bCL_CgameSystemCalls\s*\([^)]*\)\s*\{', s)
    if m:
        s = s[m.end():]
    out, pending = {}, []
    parts = re.split(r'\bcase\s+(CG_\w+)\s*:', s)
    for i in range(1, len(parts), 2):
        name, body = parts[i], parts[i + 1]
        if not body.strip():
            pending.append(name)
            continue
        body = body.split('case ')[0]
        d = {}
        for x in re.finditer(r'\bVMF\s*\(\s*(\d+)\s*\)', body):
            d[int(x.group(1))] = 'F'
        for x in re.finditer(r'\bVMA\s*\(\s*(\d+)\s*\)', body):
            d.setdefault(int(x.group(1)), 'A')
        for x in re.finditer(r'\bargs\s*\[\s*(\d+)\s*\]', body):
            d.setdefault(int(x.group(1)), 'i')
        for label in pending + [name]:
            out[label] = d
        pending = []
    for label in pending:
        out[label] = {}
    return out


def main():
    eng = engine_kinds()
    found = 0
    for game in ('jo', 'ja'):
        p = 'games/%s/cgame/cg_syscalls.cpp' % game
        t = re.sub(r'//[^\n]*', '', open(p, errors='replace').read())
        for m in re.finditer(r'Q_syscall\s*\(\s*(CG_\w+)\s*((?:,[^;]*?)?)\)\s*;', t):
            sid = m.group(1)
            if sid not in eng:
                continue
            line = t[:m.start()].count('\n') + 1
            for idx, a in enumerate(split_args(m.group(2)), start=1):
                kind = eng[sid].get(idx)
                if kind is None:
                    continue
                pf = a.startswith('PASSFLOAT')
                if kind == 'F' and not pf:
                    why = 'engine reads VMF(%d), game does not use PASSFLOAT' % idx
                elif kind in ('A', 'i') and pf:
                    why = 'game uses PASSFLOAT, engine reads %s at %d' % (
                        'VMA (a pointer)' if kind == 'A' else 'args (a plain int)', idx)
                else:
                    continue
                found += 1
                print('%s:%d  %s  argument %d = %s' % (p, line, sid, idx, a))
                print('     %s' % why)
    print('--- float-convention mismatches at the syscall boundary: %d ---' % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
