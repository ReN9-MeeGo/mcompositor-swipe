#!/usr/bin/env python3
"""Split the stripped original libnokiaswipeextension.so into per-TU relocatable
objects that objdiff can compare against our gcc 4.4.1 builds.

The .so keeps every C++ symbol in .dynsym (with sizes), so the code itself is
easy to cut out. What makes objdiff useful is putting back the relocations gcc
would have emitted, in the same shape:

  bl/b to a PLT slot           -> R_ARM_PLT32 against the imported/global symbol
  literal used as  add r, pc, r -> R_ARM_GOTPC   _GLOBAL_OFFSET_TABLE_
  literal used as  ldr r,[g, r] -> R_ARM_GOT32   symbol of that GOT slot
  literal used as  add r, g, r  -> R_ARM_GOTOFF32 label in .rodata.str1.4 /
                                   .rodata / .data / .bss
  bl to a static function       -> no relocation (gas resolves it too)

Usage: gen_target.py <orig.so> <units.json> <outdir>
"""
import json
import os
import struct
import sys

import capstone
from capstone import arm as carm

R_ARM_ABS32 = 2
R_ARM_GLOB_DAT = 21
R_ARM_JUMP_SLOT = 22
R_ARM_RELATIVE = 23
R_ARM_GOTOFF32 = 24
R_ARM_GOTPC = 25
R_ARM_GOT32 = 26
R_ARM_PLT32 = 27

PLT_HEADER = 20
PLT_ENTRY = 12


class Elf:
    def __init__(self, path):
        self.data = open(path, 'rb').read()
        d = self.data
        (self.shoff,) = struct.unpack_from('<I', d, 0x20)
        shentsize, shnum, shstrndx = struct.unpack_from('<HHH', d, 0x2e)
        self.sections = []
        for i in range(shnum):
            f = struct.unpack_from('<10I', d, self.shoff + i * shentsize)
            self.sections.append(dict(name_off=f[0], type=f[1], flags=f[2], addr=f[3],
                                      offset=f[4], size=f[5], link=f[6], info=f[7],
                                      align=f[8], entsize=f[9]))
        strtab = self.sections[shstrndx]
        for s in self.sections:
            s['name'] = self._cstr(strtab['offset'] + s['name_off'])
        self.by_name = {s['name']: s for s in self.sections}

    def _cstr(self, off):
        end = self.data.index(b'\0', off)
        return self.data[off:end].decode()

    def sec_bytes(self, name):
        s = self.by_name[name]
        return self.data[s['offset']:s['offset'] + s['size']]

    def read(self, addr, n):
        for s in self.sections:
            if s['addr'] and s['addr'] <= addr < s['addr'] + s['size'] and s['type'] != 8:
                o = s['offset'] + addr - s['addr']
                return self.data[o:o + n]
        return None

    def section_of(self, addr):
        for s in self.sections:
            if s['addr'] and s['addr'] <= addr < s['addr'] + s['size'] and s['flags'] & 2:
                return s
        return None

    def dynsyms(self):
        ds = self.by_name['.dynsym']
        strs = self.by_name['.dynstr']
        out = []
        for i in range(ds['size'] // 16):
            name, value, size, info, other, shndx = struct.unpack_from(
                '<IIIBBH', self.data, ds['offset'] + i * 16)
            out.append(dict(name=self._cstr(strs['offset'] + name), value=value, size=size,
                            bind=info >> 4, type=info & 15, shndx=shndx))
        return out

    def rels(self, name):
        s = self.by_name[name]
        out = []
        for i in range(s['size'] // 8):
            off, info = struct.unpack_from('<II', self.data, s['offset'] + i * 8)
            out.append((off, info >> 8, info & 0xff))
        return out


def is_cstring(blob, off):
    end = blob.find(b'\0', off)
    if end < 0:
        return False
    s = blob[off:end]
    return all(32 <= c < 127 or c in (9, 10, 13) for c in s)


class ObjWriter:
    """Minimal ELF32 ARM relocatable writer."""

    def __init__(self):
        self.sections = []   # dicts: name,type,flags,data,size,align,entsize,link,info
        self.syms = []       # dicts: name,value,size,bind,type,shndx
        self.rels = []       # (sym_index_key, offset, type)

    def add_section(self, name, data, type_=1, flags=0, align=4, size=None, entsize=0):
        self.sections.append(dict(name=name, type=type_, flags=flags, data=data,
                                  size=len(data) if size is None else size, align=align,
                                  entsize=entsize, link=0, info=0))
        return len(self.sections)  # index (null section is 0)

    def write(self, path, text_index, rels, attributes):
        # symbol ordering: null, locals, globals
        locs = [s for s in self.syms if s['bind'] == 0]
        globs = [s for s in self.syms if s['bind'] != 0]
        ordered = [dict(name='', value=0, size=0, bind=0, type=0, shndx=0)] + locs + globs
        index = {id(s): i for i, s in enumerate(ordered)}
        secs = list(self.sections)
        attr_idx = len(secs) + 1
        secs.append(dict(name='.ARM.attributes', type=0x70000003, flags=0, data=attributes,
                         size=len(attributes), align=1, entsize=0, link=0, info=0))
        relbuf = b''.join(struct.pack('<II', off, (index[id(sym)] << 8) | typ)
                          for sym, off, typ in sorted(rels, key=lambda r: r[1]))
        strtab = b'\0'
        name_off = {}
        for s in ordered[1:]:
            if s['name'] not in name_off:
                name_off[s['name']] = len(strtab)
                strtab += s['name'].encode() + b'\0'
        symbuf = b''
        for s in ordered:
            symbuf += struct.pack('<IIIBBH', name_off.get(s['name'], 0) if s['name'] else 0,
                                  s['value'], s['size'], (s['bind'] << 4) | s['type'], 0,
                                  s['shndx'])
        symtab_idx = len(secs) + 2
        secs.append(dict(name='.rel.text', type=9, flags=0, data=relbuf, size=len(relbuf),
                         align=4, entsize=8, link=symtab_idx, info=text_index))
        secs.append(dict(name='.symtab', type=2, flags=0, data=symbuf, size=len(symbuf),
                         align=4, entsize=16, link=symtab_idx + 1, info=len(locs) + 1))
        secs.append(dict(name='.strtab', type=3, flags=0, data=strtab, size=len(strtab),
                         align=1, entsize=0, link=0, info=0))
        shstr = b'\0'
        for s in secs:
            s['name_off'] = len(shstr)
            shstr += s['name'].encode() + b'\0'
        secs.append(dict(name='.shstrtab', type=3, flags=0, data=shstr, size=len(shstr),
                         align=1, entsize=0, link=0, info=0, name_off=0))
        secs[-1]['name_off'] = len(shstr)
        shstr += b'.shstrtab\0'
        secs[-1]['data'] = shstr
        secs[-1]['size'] = len(shstr)

        out = bytearray(52)
        for s in secs:
            while len(out) % max(s['align'], 1):
                out.append(0)
            s['offset'] = len(out)
            if s['type'] != 8:
                out += s['data']
        while len(out) % 4:
            out.append(0)
        shoff = len(out)
        out += b'\0' * 40
        for s in secs:
            out += struct.pack('<10I', s['name_off'], s['type'], s['flags'], 0, s['offset'],
                               s['size'], s['link'], s['info'], s['align'], s['entsize'])
        hdr = b'\x7fELF\x01\x01\x01\x00' + b'\0' * 8
        hdr += struct.pack('<HHIIIIIHHHHHH', 1, 40, 1, 0, 0, shoff, 0x05000000, 52, 0, 0,
                           40, len(secs) + 1, len(secs))
        out[:52] = hdr
        open(path, 'wb').write(out)


def main():
    so_path, units_path, outdir = sys.argv[1:4]
    elf = Elf(so_path)
    units = json.load(open(units_path))
    text = elf.by_name['.text']
    plt = elf.by_name['.plt']
    got = elf.by_name['.got']['addr']
    got_size = elf.by_name['.got']['size']
    dsyms = elf.dynsyms()

    jump_slots = elf.rels('.rel.plt')
    plt_name = {}
    for i, (_, symi, _) in enumerate(jump_slots):
        plt_name[plt['addr'] + PLT_HEADER + i * PLT_ENTRY] = dsyms[symi]['name']
    got_name = {}
    got_local = {}
    for off, symi, typ in elf.rels('.rel.dyn'):
        if got <= off < got + elf.by_name['.got']['size']:
            if typ in (R_ARM_GLOB_DAT, R_ARM_ABS32) and symi:
                got_name[off - got] = dsyms[symi]['name']
            elif typ == R_ARM_RELATIVE:
                (val,) = struct.unpack('<I', elf.read(off, 4))
                got_local[off - got] = val

    # moc tables referenced from each staticMetaObject {superdata, stringdata, data, extra}
    moc_tables = {}
    for s in dsyms:
        if s['name'].endswith('16staticMetaObjectE') and s['shndx']:
            n = s['name'][3:]
            ln = ''
            while n[0].isdigit():
                ln += n[0]; n = n[1:]
            cls = n[:int(ln)]
            sd, dd = struct.unpack('<II', elf.read(s['value'] + 4, 8))
            moc_tables[sd] = 'qt_meta_stringdata_' + cls
            moc_tables[dd] = 'qt_meta_data_' + cls

    funcs = {}
    for s in dsyms:
        if s['type'] == 2 and s['shndx'] and text['addr'] <= s['value'] < text['addr'] + text['size']:
            funcs.setdefault(s['value'], s)
    lo_all = min(u['start'] for u in units.values()) if units else text['addr']

    md = capstone.Cs(capstone.CS_ARCH_ARM, capstone.CS_MODE_ARM)
    md.detail = True

    def insn_at(addr):
        b = elf.read(addr, 4)
        try:
            return next(md.disasm(b, addr))
        except StopIteration:
            return None

    # Static functions: direct bl targets that are not exported.
    tstart, tend = lo_all, text['addr'] + text['size']
    exported = sorted((a, a + f['size']) for a, f in funcs.items())

    def inside_exported(t):
        return any(s < t < e for s, e in exported)

    for a in range(tstart, tend, 4):
        i = insn_at(a)
        if i and i.id == carm.ARM_INS_BL and i.operands \
                and i.operands[0].type == carm.ARM_OP_IMM:
            t = i.operands[0].imm
            if tstart <= t < tend and t not in funcs and not inside_exported(t):
                funcs[t] = dict(name='FUN_%05x' % t, value=t, size=0, bind=0, type=2)
    starts = sorted(funcs)
    for k, a in enumerate(starts):
        f = funcs[a]
        nxt = starts[k + 1] if k + 1 < len(starts) else tend
        if f['size'] == 0:
            f['size'] = nxt - a
        elif a + f['size'] < nxt:
            # gap after an exported function: unreferenced static code
            g = a + f['size']
            pad = (b'\0\0\0\0', struct.pack('<I', 0xe320f000), struct.pack('<I', 0xe1a00000))
            if any(elf.read(x, 4) not in pad for x in range(g, nxt, 4)):
                funcs[g] = dict(name='FUN_%05x' % g, value=g, size=nxt - g, bind=0, type=2)
    starts = sorted(funcs)

    os.makedirs(outdir, exist_ok=True)
    attributes = elf.sec_bytes('.ARM.attributes')
    report = {}
    for uname, u in units.items():
        lo, hi = u['start'], u['end']
        ufuncs = [funcs[a] for a in starts if lo <= a < hi]
        w = ObjWriter()
        code = bytearray(elf.read(lo, hi - lo))
        text_idx = w.add_section('.text', b'', flags=6, align=8)
        rodata = elf.sec_bytes('.rodata')
        ro = elf.by_name['.rodata']
        data_secs = {}

        def sec_index(name):
            if name not in data_secs:
                if name == '.rodata.str1.4':
                    data_secs[name] = w.add_section(name, rodata, flags=0x32, align=4, entsize=1)
                elif name == '.rodata':
                    data_secs[name] = w.add_section(name, rodata, flags=2, align=4)
                elif name == '.bss':
                    b = elf.by_name['.bss']
                    data_secs[name] = w.add_section(name, b'', type_=8, flags=3,
                                                    size=b['size'], align=4)
                else:
                    data_secs[name] = w.add_section(name, elf.sec_bytes(name), flags=3, align=4)
            return data_secs[name]

        sym_cache = {}

        def undef(name):
            if name not in sym_cache:
                s = dict(name=name, value=0, size=0, bind=1, type=0, shndx=0)
                w.syms.append(s)
                sym_cache[name] = s
            return sym_cache[name]

        def local_label(addr):
            key = ('L', addr)
            if key in sym_cache:
                return sym_cache[key]
            s = elf.section_of(addr)
            if s is None:
                return None
            if s['name'] == '.rodata':
                if addr in moc_tables:
                    secname, name, typ = '.rodata', moc_tables[addr], 1
                elif is_cstring(rodata, addr - ro['addr']):
                    secname, name, typ = '.rodata.str1.4', '.LC_%05x' % addr, 0
                else:
                    secname, name, typ = '.rodata', '.LANCHOR_%05x' % addr, 0
                base = ro['addr']
            elif s['name'] in ('.data', '.bss', '.data.rel.ro'):
                secname, name, typ = s['name'], 'DAT_%05x' % addr, 1
                base = s['addr']
            elif s['name'] == '.text':
                if addr not in funcs:
                    print('  ! text pointer %x is not a known function start' % addr)
                    return None
                nm = funcs[addr]['name']
                return defined.get(nm) or undef(nm)
            else:
                return None
            sym = dict(name=name, value=addr - base, size=0, bind=0, type=typ,
                       shndx=sec_index(secname))
            w.syms.append(sym)
            sym_cache[key] = sym
            return sym

        rels = []
        stats = dict(plt=0, gotpc=0, got32=0, gotoff=0, const=0, unknown=0)
        defined = {}
        for f in ufuncs:
            fs = dict(name=f['name'], value=f['value'] - lo, size=f['size'],
                      bind=f['bind'] if f['bind'] else 0, type=2, shndx=text_idx)
            w.syms.append(fs)
            defined[f['name']] = fs
        for f in ufuncs:
            fa, fe = f['value'], f['value'] + f['size']
            insns = {}
            data_words = set()
            for a in range(fa, fe, 4):
                if a in data_words:
                    continue
                i = insn_at(a)
                insns[a] = i
                if i is None:
                    continue
                for op in i.operands:
                    if op.type == carm.ARM_OP_MEM and op.mem.base == carm.ARM_REG_PC:
                        t = a + 8 + op.mem.disp
                        if fa <= t < fe:
                            n = 8 if (i.mnemonic.startswith('vldr') and i.op_str.startswith('d')) \
                                or i.mnemonic.startswith('ldrd') else 4
                            for x in range(t, t + n, 4):
                                data_words.add(x)
            # second pass with the final data set
            literal_kind = {}
            for a in range(fa, fe, 4):
                if a in data_words:
                    continue
                i = insns.get(a) or insn_at(a)
                if i is None or not i.mnemonic.startswith('ldr') or len(i.operands) != 2:
                    continue
                op = i.operands[1]
                if op.type != carm.ARM_OP_MEM or op.mem.base != carm.ARM_REG_PC:
                    continue
                lit = a + 8 + op.mem.disp
                if not (fa <= lit < fe) or lit in literal_kind:
                    continue
                reg = i.operands[0].reg
                (val,) = struct.unpack('<I', elf.read(lit, 4))
                kind = None
                b = a + 4
                steps = 0
                while b < fe and steps < 64:
                    if b in data_words:
                        b += 4
                        continue
                    j = insn_at(b)
                    steps += 1
                    if j is None:
                        b += 4
                        continue
                    regs_read, regs_written = j.regs_access()
                    if reg in regs_read:
                        ops = j.operands
                        m = j.mnemonic
                        if m == 'add' and len(ops) == 3 and ops[1].type == carm.ARM_OP_REG \
                                and ops[2].type == carm.ARM_OP_REG and ops[2].shift.type == 0:
                            other = ops[1].reg if ops[2].reg == reg else ops[2].reg
                            if other == carm.ARM_REG_PC:
                                kind = ('gotpc', b)
                            else:
                                kind = ('gotoff', None)
                        elif m.startswith('ldr') and len(ops) == 2 and ops[1].type == carm.ARM_OP_MEM \
                                and ops[1].mem.index != 0 and ops[1].shift.type == 0:
                            kind = ('got32', None)
                        elif m.startswith('str') and len(ops) == 2 and ops[1].type == carm.ARM_OP_MEM \
                                and ops[1].mem.index == reg:
                            kind = ('got32', None)
                        else:
                            kind = ('const', None)
                        break
                    if reg in regs_written:
                        break
                    if j.mnemonic in ('b', 'bx', 'pop', 'ldm') and j.cc == carm.ARM_CC_AL:
                        break
                    b += 4
                if kind is None:
                    kind = ('const', None)
                literal_kind[lit] = (kind, val)

            for lit, ((k, pcadd), val) in literal_kind.items():
                off = lit - lo
                if k == 'gotpc' and (got - (pcadd + 8)) & 0xffffffff == val:
                    struct.pack_into('<I', code, off, (lit - (pcadd + 8)) & 0xffffffff)
                    rels.append((undef('_GLOBAL_OFFSET_TABLE_'), off, R_ARM_GOTPC))
                    stats['gotpc'] += 1
                elif k == 'got32' and val in got_name:
                    struct.pack_into('<I', code, off, 0)
                    nm = got_name[val]
                    rels.append((defined.get(nm) or undef(nm), off, R_ARM_GOT32))
                    stats['got32'] += 1
                elif k == 'got32' and val in got_local:
                    sym = local_label(got_local[val])
                    if sym is None:
                        stats['unknown'] += 1
                        continue
                    struct.pack_into('<I', code, off, 0)
                    rels.append((sym, off, R_ARM_GOT32))
                    stats['got32'] += 1
                elif k == 'gotoff' or (k == 'got32' and val >= got_size):
                    sym = local_label((got + val) & 0xffffffff)
                    if sym is None:
                        stats['unknown'] += 1
                        print('  ? %s lit@%x gotoff -> %x' % (f['name'], lit, (got + val) & 0xffffffff))
                        continue
                    struct.pack_into('<I', code, off, 0)
                    rels.append((sym, off, R_ARM_GOTOFF32))
                    stats['gotoff'] += 1
                elif k == 'const':
                    stats['const'] += 1
                else:
                    stats['unknown'] += 1
                    print('  ? %s lit@%x kind=%s val=%x' % (f['name'], lit, k, val))

            # branches into the PLT
            for a in range(fa, fe, 4):
                if a in data_words:
                    continue
                i = insns.get(a)
                if i is None or i.id not in (carm.ARM_INS_B, carm.ARM_INS_BL):
                    continue
                t = i.operands[0].imm
                if t in plt_name:
                    nm = plt_name[t]
                    word = struct.unpack_from('<I', code, a - lo)[0]
                    struct.pack_into('<I', code, a - lo, (word & 0xff000000) | 0xfffffe)
                    rels.append((defined.get(nm) or undef(nm), a - lo, R_ARM_PLT32))
                    stats['plt'] += 1

            # mapping symbols
            state = None
            for a in range(fa, fe, 4):
                st = '$d' if a in data_words else '$a'
                if st != state:
                    w.syms.append(dict(name=st, value=a - lo, size=0, bind=0, type=0,
                                       shndx=text_idx))
                    state = st

        w.sections[text_idx - 1]['data'] = bytes(code)
        w.sections[text_idx - 1]['size'] = len(code)
        w.write(os.path.join(outdir, uname + '.o'), text_idx, rels, attributes)
        report[uname] = dict(functions=len(ufuncs), **stats)
        print('%-32s %3d funcs  %s' % (uname, len(ufuncs), stats))
    json.dump({'%05x' % a: funcs[a]['name'] for a in starts},
              open(os.path.join(outdir, 'functions.json'), 'w'), indent=1)


if __name__ == '__main__':
    main()
