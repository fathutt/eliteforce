#!/usr/bin/env python3
"""Trampolines whose pointer disagrees with the engine's: depth, then target."""
import re
import sys
import importlib.util

# ACCEPTED, with the reasons in the docstring above. Game, trampoline,
# 1-based parameter.
ACCEPTED = {
    ('jo', 'cgi_UI_Menu_Paint', 1),
    ('ja', 'cgi_UI_Menu_Paint', 1),
    ('ja', 'cgi_UI_GetMenuItemInfo', 7),
}

# A parameter list can hold a default-value comment, and that comment carries
# asterisks: "const float scale /*= 1.0f*/" counts two of them and looks like a
# pointer to a pointer. Six of the thirteen rows the first version of this
# printed were that, which is a statement about the scan and not about the
# tree.
JUNK = ('', '0', 'void', '...')


def clean(p):
    p = re.sub(r'/\*.*?\*/', '', p, flags=re.S)
    p = re.sub(r'=.*$', '', p)
    return ' '.join(p.split())


def stars(p):
    return re.sub(r'\[[^\]]*\]', '*', p).count('*')


def base(p):
    """The pointed-to type, with const, signedness and the name taken off."""
    p = re.sub(r'\[[^\]]*\]', '', p)
    toks = [t for t in re.split(r'[\s\*&]+', p)
            if t and t not in ('const', 'unsigned', 'signed', 'struct', 'enum', '...')]
    return toks[0] if toks else ''


def main():
    spec = importlib.util.spec_from_file_location(
        'tc', 'tools/verify/scan_tramp_const.py')
    tc = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tc)

    eng = tc.engine_decls()
    callee = tc.dispatcher_callees()
    found = 0
    compared = 0

    for game in ('jo', 'ja'):
        paired = total = 0
        for fn, (params, sid) in sorted(tc.trampolines(game).items()):
            total += 1
            target = next((c for c in callee.get(sid, []) if c in eng), None)
            if not target:
                continue
            paired += 1
            pa = [clean(x) for x in tc.split_params(params)]
            for ef, ep in sorted(eng[target]):
                pb = [clean(y) for y in tc.split_params(ep)]
                for i, (x, y) in enumerate(zip(pa, pb)):
                    if x in JUNK or y in JUNK:
                        continue
                    if stars(x) != stars(y):
                        if (game, fn, i + 1) in ACCEPTED:
                            continue
                        found += 1
                        print('%s  %s -> %s -> %s  (%s)'
                              % (game, fn, sid, target, ef))
                        print('     parameter %d  DEPTH  trampoline: %-24s'
                              ' engine: %s' % (i + 1, x, y))
                        continue
                    if stars(x) == 0:
                        continue
                    compared += 1
                    if base(x) == base(y):
                        continue
                    found += 1
                    print('%s  %s -> %s -> %s  (%s)' % (game, fn, sid, target, ef))
                    print('     parameter %d  TARGET trampoline: %-24s engine: %s'
                          % (i + 1, x, y))
                break
        print('    [%s: %d trampolines, %d paired]' % (game, total, paired))

    print('    [%d pointer parameter(s) compared for target type, '
          '%d accepted depth row(s)]' % (compared, len(ACCEPTED)))
    print('--- trampoline pointers disagreeing with the engine: %d ---' % found)
    return 1 if found else 0


if __name__ == '__main__':
    sys.exit(main())
