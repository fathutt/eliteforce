#!/usr/bin/env python3
"""Trampolines that drop a const the engine declares.

WHY THE COMPILER CANNOT DO THIS. The cgame reaches the engine through NUMBERED
SYSCALLS - cgi_S_StartSound's whole body is Q_syscall( CG_S_STARTSOUND, ... ) -
so nothing makes the two signatures agree. Not the compiler, not the linker.
When a trampoline drops a const the engine declares, everyone calling the
trampoline is told the engine may write through their buffer when it has
promised not to.

HOW THE TWO ENDS ARE PAIRED, and this is the part the first version got wrong.
It paired by NAME, stripping the cgi_ prefix and looking the rest up among the
engine's declarations. That works for cgi_S_StartSound and it does not work for
cgi_AddCommand (the engine calls it CL_AddCgameCommand), cgi_Argc (Cmd_Argc),
cgi_Args (Cmd_ArgsBuffer) or most of the rest: MEASURED, name-pairing reached
34 of 89 trampolines in Outcast and 36 of 96 in Academy, so its clean run
covered 38 per cent of the surface while reporting as though it covered all of
it.

The reliable pairing runs through the dispatcher, in three steps:

    cgi_X            its body names a syscall id      Q_syscall( CG_Y, ... )
    case CG_Y:       its body names the engine call   Cmd_ArgsBuffer( ... )
    Cmd_ArgsBuffer   declared in code/ or shared/     with its real signature

Every one of the 91 trampolines in Outcast maps to a syscall id, and every one
of those ids has a dispatcher body naming an engine call.

WHAT IS COMPARED. Positionally, one question per parameter: does the engine say
const here and the trampoline not? Nothing else about the parameter is looked
at, because the two ends legitimately differ in parameter names and in typedefs
(int entchannel against soundChannel_t entchannel), and comparing whole
parameter lists "apart from const" therefore finds nothing at all - measured,
on the tree that demonstrably had the fault.

WHAT IT STILL WILL NOT CATCH: a trampoline whose dispatcher case calls more
than one engine function (the first is taken), arguments that the dispatcher
rearranges on the way through, and anything about the types other than const.

    python3 tools/verify/scan_tramp_const.py

Exit 1 when anything is found.
"""
import os
import re
import glob
import sys

RX_DECL = re.compile(
    r'^\s*(?:extern\s+)?(?:[\w:]+[\s\*&]+){1,3}(\w+)\s*\(([^;{)]*)\)\s*[;{]', re.M)

SKIP = ('VMA', 'VMF', 'if', 'for', 'while', 'switch', 'return', 'sizeof', 'case')


def split_params(s):
    out, depth, cur = [], 0, ''
    for ch in s:
        if ch in '<(':
            depth += 1
        elif ch in '>)':
            depth -= 1
        if ch == ',' and depth == 0:
            out.append(cur); cur = ''
        else:
            cur += ch
    if cur.strip():
        out.append(cur)
    return [p.strip() for p in out]


def engine_decls():
    """Engine headers, the renderer's table, and the dispatcher's own file.

    Half the dispatcher does not call a free function at all - it calls through
    re, the refexport_t of function pointers the renderer hands over. Those
    fields carry full signatures, so they are declarations like any other and
    are read here as such. Without them the pairing reached 45 of 91
    trampolines in Outcast.

    The rest of what was unpaired turned out not to be unpairable at all. Every
    one of the seventeen leftovers in Outcast and twenty in Academy names a
    real engine function in its case body - CL_GetSnapshot, CL_AddCgameCommand,
    CL_HudOpenByName - and all of them are defined IN cl_cgame.cpp, the very
    file the dispatcher lives in, and declared in no header anywhere. Reading
    only headers could never reach them. So that file is read too, and only for
    names no header already declares, which keeps headers authoritative and
    lets the file fill nothing but the genuine gaps.

    ONE HOLE IS LEFT OPEN DELIBERATELY. Com_Printf and Com_Error are declared
    in qcommon.h, and this does not see them, because a declaration decorated
    on BOTH ends - void NORETURN QDECL Com_Error( int, const char *, ... )
    Q_PRINTF_FORMAT( 2, 3 ); - ends in an attribute rather than the semicolon
    the pattern wants. Allowing leading decorations is cheap and is done here
    (1916 names to 2410). Allowing trailing ones is not: the obvious pattern
    for it backtracks so badly that the scan did not finish in two minutes.
    Both trampolines already pass their string const through, so what is bought
    by that risk is two pairings and no findings. Left out on purpose.
    """
    out = {}
    # REPO-01: code/ and shared/ are src/ minus src/game. A glob is not a
    # path literal, so the relayout's literal pass never saw this line, and
    # the scan paired 65 trampolines of 92 instead of 90 until it was fixed.
    for p in glob.glob('src/**/*.h', recursive=True):
        if 'third_party' in p or p.startswith('src/game/'):
            continue
        try:
            s = re.sub(r'//[^\n]*', '', open(p, errors='replace').read())
        except OSError:
            continue
        for m in RX_DECL.finditer(s):
            out.setdefault(m.group(1), set()).add((p, ' '.join(m.group(2).split())))

    rp = 'src/render/common/tr_public.h'
    try:
        s = re.sub(r'//[^\n]*', '', open(rp, errors='replace').read())
        end = s.index('} refexport_t;')
        start = s.rindex('typedef struct {', 0, end)
        for m in re.finditer(r'\(\s*\*\s*(\w+)\s*\)\s*\(([^;]*)\)\s*;', s[start:end], re.S):
            out.setdefault(m.group(1), set()).add((rp + ' (refexport_t)', ' '.join(m.group(2).split())))
    except (OSError, ValueError):
        pass

    dp = 'src/client/cl_cgame.cpp'
    try:
        s = re.sub(r'//[^\n]*', '', open(dp, errors='replace').read())
        for m in RX_DECL.finditer(s):
            if m.group(1) not in out:
                out[m.group(1)] = {(dp, ' '.join(m.group(2).split()))}
    except OSError:
        pass
    return out


def dispatcher_callees(path='src/client/cl_cgame.cpp'):
    """case CG_X -> the engine functions its body calls, fall-through shared."""
    s = re.sub(r'//[^\n]*', '', open(path, errors='replace').read())
    m = re.search(r'\bCL_CgameSystemCalls\s*\([^)]*\)\s*\{', s)
    if m:
        s = s[m.end():]
    out, pending = {}, []
    parts = re.split(r'\bcase\s+(CG_\w+)\s*:', s)
    for i in range(1, len(parts), 2):
        name, body = parts[i], parts[i + 1]
        if not body.strip():
            pending.append(name); continue
        b = body.split('case ')[0]
        calls = [x.group(1) for x in re.finditer(r'\b(?:re\.)?(\w+)\s*\(', b)]
        calls = [c for c in calls if c not in SKIP]
        for label in pending + [name]:
            out[label] = calls
        pending = []
    for label in pending:
        out[label] = []
    return out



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


def trampolines(game):
    """cgi_X -> (parameter list, syscall id)"""
    t = re.sub(r'//[^\n]*', '', open(game_source(game, 'cgame/cg_syscalls.cpp'), errors='replace').read())
    out = {}
    for m in re.finditer(r'([\w\*\s]+?)\b(cgi_\w+)\s*\(([^)]*)\)\s*\{(.*?)\n\}', t, re.S):
        sid = re.search(r'Q_syscall\s*\(\s*(CG_\w+)', m.group(4))
        if sid:
            out[m.group(2)] = (' '.join(m.group(3).split()), sid.group(1))
    return out


def main():
    eng = engine_decls()
    callee = dispatcher_callees()
    found = 0
    for game in ('jo', 'ja'):
        paired = total = 0
        for fn, (params, sid) in sorted(trampolines(game).items()):
            total += 1
            target = next((c for c in callee.get(sid, []) if c in eng), None)
            if not target:
                continue
            paired += 1
            pa = split_params(params)
            for ef, ep in sorted(eng[target]):
                pb = split_params(ep)
                for i, (x, y) in enumerate(zip(pa, pb)):
                    if 'const' in y and 'const' not in x:
                        found += 1
                        print('%s  %s -> %s -> %s  (%s)' % (game, fn, sid, target, ef))
                        print('     parameter %d  trampoline: %-32s engine: %s' % (i + 1, x, y))
                break
        print('    [%s: %d trampolines, %d paired]' % (game, total, paired))
    print('--- trampolines dropping a const the engine declares: %d ---' % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
