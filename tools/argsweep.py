#!/usr/bin/env python3
# argsweep.py UNIT: per function, compare the constant r1-r3 arguments of each callee
# (target vs ours), to catch wrong literal/default arguments that call diffs miss.
import sys, re, subprocess, collections
U = sys.argv[1]
def funcs(o):
    out = subprocess.run(['nm', '-C', '--defined-only', o], capture_output=True, text=True).stdout
    return sorted({l.split(' ', 2)[2] for l in out.splitlines() if ' T ' in l or ' t ' in l or ' W ' in l})
def calls(o, fn):
    s = subprocess.run(['python3', 'tools/disasm.py', o, fn], capture_output=True, text=True).stdout
    res = collections.Counter(); regs = {}
    for l in s.splitlines():
        r = re.search(r'R_ARM_(PLT32|CALL|JUMP24)\s+(.*)', l)
        if r:
            args = tuple(sorted((k, v) for k, v in regs.items() if k != 'r0'))
            res[(r.group(2).strip(), args)] += 1; regs = {}; continue
        m = re.match(r'\s*[0-9a-f]+:\t(\S+)\s*(.*)', l)
        if not m: continue
        op, a = m.groups()
        mm = re.match(r'(r[0-3]), (.*)', a)
        if mm:
            regs[mm.group(1)] = (op + ' ' + mm.group(2)) if op in ('mov', 'mvn') and mm.group(2).startswith('#') else None
            if regs[mm.group(1)] is None: del regs[mm.group(1)]
    return res
T, O = 'build/target/%s.o' % U, 'build/base/%s.o' % U
ours = set(funcs(O))
for fn in funcs(T):
    if fn not in ours: continue
    a, b = calls(T, fn), calls(O, fn)
    ka = {k for k in a}; kb = {k for k in b}
    # only report callees present on both sides whose constant args differ
    bycallee = lambda s: collections.defaultdict(set, {})
    da = collections.defaultdict(collections.Counter); db = collections.defaultdict(collections.Counter)
    for (c, g), n in a.items(): da[c][g] += n
    for (c, g), n in b.items(): db[c][g] += n
    for c in sorted(set(da) & set(db)):
        if c.startswith(('QVariant::~', '__cxa', 'QString::free', 'QByteArray')): continue
        ga = {g for g in da[c] if g}; gb = {g for g in db[c] if g}
        if ga != gb:
            print('%s\n    %s\n      T %s\n      O %s' % (fn[:90], c[:70], sorted(ga - gb), sorted(gb - ga)))
