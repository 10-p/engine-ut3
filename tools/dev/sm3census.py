#!/usr/bin/env python3
"""Census of the Direct3D 9 shader bytecode in a UE3 shader cache: what a translator to another shading language
has to understand to run every cached shader.

  sm3census.py <cache.upk> [<cache.upk> ...]

Walks every instruction of every cached shader and prints, for vertex and pixel shaders apart: shader model
versions, the opcodes with their counts and the number of shaders that use each, register types, input and output
semantics, sampler kinds, source and destination modifiers, relative addressing, comparison controls of flow
instructions, and the largest register numbers. Caches are read with shadercache.py (retail's
RefShaderCache-PC-D3D-SM3.upk, or a mod's LocalShaderCache).
"""
import struct, sys, collections, os
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import shadercache

OPS = {0: 'nop', 1: 'mov', 2: 'add', 3: 'sub', 4: 'mad', 5: 'mul', 6: 'rcp', 7: 'rsq', 8: 'dp3', 9: 'dp4', 10: 'min',
       11: 'max', 12: 'slt', 13: 'sge', 14: 'exp', 15: 'log', 16: 'lit', 17: 'dst', 18: 'lrp', 19: 'frc',
       20: 'm4x4', 21: 'm4x3', 22: 'm3x4', 23: 'm3x3', 24: 'm3x2', 25: 'call', 26: 'callnz', 27: 'loop', 28: 'ret',
       29: 'endloop', 30: 'label', 31: 'dcl', 32: 'pow', 33: 'crs', 34: 'sgn', 35: 'abs', 36: 'nrm', 37: 'sincos',
       38: 'rep', 39: 'endrep', 40: 'if', 41: 'ifc', 42: 'else', 43: 'endif', 44: 'break', 45: 'breakc', 46: 'mova',
       47: 'defb', 48: 'defi', 64: 'texcoord', 65: 'texkill', 66: 'texld', 78: 'expp', 79: 'logp', 80: 'cnd',
       81: 'def', 88: 'cmp', 89: 'bem', 90: 'dp2add', 91: 'dsx', 92: 'dsy', 93: 'texldd', 94: 'setp', 95: 'texldl',
       96: 'breakp'}
REG = {0: 'temp r', 1: 'input v', 2: 'const c', 3: 'addr a0 (vs) / texture t (ps)', 4: 'rastout', 5: 'attrout',
       6: 'output o', 7: 'constint i', 8: 'colorout oC', 9: 'depthout oDepth', 10: 'sampler s', 11: 'const2',
       12: 'const3', 13: 'const4', 14: 'constbool b', 15: 'loop aL', 16: 'tempfloat16', 17: 'misc (vPos, vFace)',
       18: 'label', 19: 'predicate p0'}
USAGE = {0: 'POSITION', 1: 'BLENDWEIGHT', 2: 'BLENDINDICES', 3: 'NORMAL', 4: 'PSIZE', 5: 'TEXCOORD', 6: 'TANGENT',
         7: 'BINORMAL', 8: 'TESSFACTOR', 9: 'POSITIONT', 10: 'COLOR', 11: 'FOG', 12: 'DEPTH', 13: 'SAMPLE'}
SRCMOD = {0: 'none', 1: 'neg', 2: 'bias', 3: 'biasneg', 4: 'sign', 5: 'signneg', 6: 'comp', 7: 'x2', 8: 'x2neg',
          9: 'dz', 10: 'dw', 11: 'abs', 12: 'absneg', 13: 'not'}
SAMPLER = {0: 'unknown', 2: '2D', 3: 'cube', 4: 'volume'}
CMP = {1: 'gt', 2: 'eq', 3: 'ge', 4: 'lt', 5: 'ne', 6: 'le'}
NO_DST = {'if', 'ifc', 'loop', 'rep', 'call', 'callnz', 'label', 'breakc', 'breakp', 'else', 'endif', 'endloop',
          'endrep', 'ret', 'break', 'nop'}

class Stats:
    def __init__(self):
        self.shaders = 0
        self.versions = collections.Counter()
        self.ops = collections.Counter(); self.op_shaders = collections.Counter()
        self.regs = collections.Counter(); self.reg_shaders = collections.Counter()
        self.dcl_in = collections.Counter(); self.dcl_out = collections.Counter(); self.samplers = collections.Counter()
        self.srcmod = collections.Counter(); self.dstmod = collections.Counter(); self.shift = collections.Counter()
        self.relative = collections.Counter(); self.control = collections.Counter(); self.misc = collections.Counter()
        self.maxreg = collections.Counter(); self.maxlen = 0; self.unknown = collections.Counter()
        self.writemask_partial_out = 0

def regtype(tok): return ((tok >> 28) & 7) | ((tok >> 8) & 0x18)

def walk(code, st, vertex):
    n = len(code) // 4
    toks = struct.unpack_from('<%dI' % n, code, 0)
    st.shaders += 1
    st.versions['%s_%d_%d' % ('vs' if toks[0] >> 16 == 0xFFFE else 'ps', (toks[0] >> 8) & 255, toks[0] & 255)] += 1
    seen_ops = set(); seen_regs = set(); i = 1; ninstr = 0
    while i < n:
        t = toks[i]
        if t & 0xFFFF == 0xFFFE: i += 1 + ((t >> 16) & 0x7FFF); continue        # comment
        if t == 0x0000FFFF: break
        op = t & 0xFFFF; ln = (t >> 24) & 15; name = OPS.get(op)
        if name is None: st.unknown[op] += 1; name = 'op%d' % op
        ctl = (t >> 16) & 255
        if name == 'texld' and ctl & 1: name = 'texldp'
        elif name == 'texld' and ctl & 2: name = 'texldb'
        st.ops[name] += 1; seen_ops.add(name); ninstr += 1
        p = toks[i + 1:i + 1 + ln]
        if name in ('ifc', 'breakc', 'setp'): st.control[name + ' ' + CMP.get(ctl, str(ctl))] += 1
        if name == 'dcl':
            u, d = p[0], p[1]; rt = regtype(d); num = d & 0x7FF
            if rt == 10: st.samplers[SAMPLER.get((u >> 27) & 15, str((u >> 27) & 15))] += 1
            elif rt == 17: st.misc['vPos' if num == 0 else 'vFace'] += 1
            else:
                sem = '%s%d' % (USAGE.get(u & 31, str(u & 31)), (u >> 16) & 15)
                (st.dcl_out if rt == 6 or (vertex and rt in (4, 5)) else st.dcl_in)[sem] += 1
                if rt == 6 and (d >> 16) & 15 != 15: st.writemask_partial_out += 1
            seen_regs.add(rt); st.maxreg[rt] = max(st.maxreg[rt], num)
        elif name in ('def', 'defi', 'defb'):
            d = p[0]; rt = regtype(d); seen_regs.add(rt); st.maxreg[rt] = max(st.maxreg[rt], d & 0x7FF)
            st.misc[name + ' (constants in the code)'] += 1
        else:
            k = 0; first = True
            while k < len(p):
                tok = p[k]; rt = regtype(tok); num = tok & 0x7FF
                st.regs[rt] += 1; seen_regs.add(rt)
                if rt != 18: st.maxreg[rt] = max(st.maxreg[rt], num)
                is_dst = first and name not in NO_DST
                rel = bool(tok & 0x2000)
                if is_dst:
                    m = (tok >> 20) & 15
                    if m & 1: st.dstmod['saturate'] += 1
                    if m & 2: st.dstmod['partial precision'] += 1
                    if m & 4: st.dstmod['centroid'] += 1
                    if (tok >> 24) & 15: st.shift[(tok >> 24) & 15] += 1
                    if rel: st.relative['destination ' + REG.get(rt, str(rt))] += 1
                else:
                    st.srcmod[SRCMOD.get((tok >> 24) & 15, str((tok >> 24) & 15))] += 1
                    if rel:
                        a = p[k + 1]
                        st.relative['%s[%s]' % (REG.get(rt, str(rt)), REG.get(regtype(a), str(regtype(a))))] += 1
                    if rt == 17: st.misc['use of ' + ('vPos' if num == 0 else 'vFace')] += 1
                k += 2 if rel else 1; first = False
        i += 1 + ln
    for o in seen_ops: st.op_shaders[o] += 1
    for r in seen_regs: st.reg_shaders[r] += 1
    st.maxlen = max(st.maxlen, ninstr)

def table(title, counter, shaders=None, names=None):
    if not counter: return
    print('  ' + title)
    for k, v in sorted(counter.items(), key=lambda kv: -kv[1]):
        label = names.get(k, str(k)) if names else str(k)
        extra = '  in %d shaders' % shaders[k] if shaders else ''
        print('    %-34s %9d%s' % (label, v, extra))

def main():
    if len(sys.argv) < 2: print(__doc__); return
    vs, ps = Stats(), Stats()
    for path in sys.argv[1:]:
        _, _, _, _, shaders, _ = shadercache.load(path)
        for s in shaders:
            first, = struct.unpack_from('<I', s.code, 0)
            vertex = first >> 16 == 0xFFFE
            walk(s.code, vs if vertex else ps, vertex)
    for title, st in (('VERTEX SHADERS', vs), ('PIXEL SHADERS', ps)):
        print('%s: %d, longest %d instructions' % (title, st.shaders, st.maxlen))
        table('versions', st.versions)
        table('opcodes (uses, shaders)', st.ops, st.op_shaders)
        table('unknown opcodes', st.unknown)
        table('register types (operands, shaders)', st.regs, st.reg_shaders, REG)
        table('largest register number', st.maxreg, None, REG)
        table('input semantics', st.dcl_in); table('output semantics', st.dcl_out)
        if st.writemask_partial_out: print('    outputs declared with a partial write mask: %d' % st.writemask_partial_out)
        table('samplers', st.samplers); table('source modifiers', st.srcmod); table('destination modifiers', st.dstmod)
        table('result shifts', st.shift); table('relative addressing', st.relative)
        table('comparisons of flow control', st.control); table('other', st.misc)
        print()

if __name__ == '__main__': main()
