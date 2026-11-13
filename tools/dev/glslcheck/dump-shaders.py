#!/usr/bin/env python3
"""Writes the bytecode of every shader of shader caches into one file for glslcheck.

  dump-shaders.py <out.bin> <cache.upk> [<cache.upk> ...]

Format: "SM3D", count, then per shader: name length, name (the shader type), code length in bytes, code.
"""
import struct, sys, os
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import shadercache

def main():
    out, caches = sys.argv[1], sys.argv[2:]
    shaders = []
    for path in caches:
        shaders += shadercache.load(path)[4]
    with open(out, 'wb') as f:
        f.write(b'SM3D' + struct.pack('<I', len(shaders)))
        for s in shaders:
            name = s.type.encode('latin1')
            f.write(struct.pack('<I', len(name)) + name + struct.pack('<I', len(s.code)) + s.code)
    print('%d shaders -> %s' % (len(shaders), out))

if __name__ == '__main__': main()
