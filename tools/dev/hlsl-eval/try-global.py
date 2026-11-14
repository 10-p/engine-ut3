#!/usr/bin/env python3
"""Tries vkd3d's HLSL compiler on the engine's global shaders (the ones that need no material): every
IMPLEMENT_SHADER_TYPE with a file, an entry point and a frequency, compiled to Direct3D 9 bytecode."""
import re, subprocess, glob, os, collections
REPO='/home/ion/WorkUT3/engine-ut3'; V='/home/ion/WorkUT3/external/vkd3d-build/vkd3d-compiler'; OUT='/home/ion/WorkUT3/.cache/vkd3d-eval'
types=set()
for f in glob.glob(REPO+'/Source/Engine/Src/*.cpp')+glob.glob(REPO+'/Source/Engine/Inc/*.h'):
    t=open(f,encoding='latin-1').read()
    for m in re.finditer(r'IMPLEMENT_SHADER_TYPE\w*\(\s*[^,]*,\s*([^,]+),\s*TEXT\("(\w+)"\)\s*,\s*TEXT\("(\w+)"\)\s*,\s*(SF_\w+)',t):
        types.add((m.group(2),m.group(3),m.group(4)))
ok=collections.Counter(); errs=collections.Counter(); fails=[]
for file,entry,freq in sorted(types):
    path=REPO+'/Engine/Shaders/'+file+'.usf'
    if not os.path.exists(path): continue
    src=open(path,encoding='latin-1').read()
    if 'Material.usf' in src or 'VertexFactory.usf' in src: continue
    ps=freq=='SF_Pixel'
    w=OUT+'/wrap.hlsl'
    open(w,'w').write('#define PIXELSHADER %d\n#define VERTEXSHADER %d\n#define COMPILER_HLSL 1\n#define SUPPORTS_FP_BLENDING 1\n#define COMPILER_SUPPORTS_ATTRIBUTES 1\n#include "%s"\n'%(ps,not ps,path))
    r=subprocess.run([V,'--allow-half-globals','-x','hlsl','-b','d3dbc','-p','ps_3_0' if ps else 'vs_3_0','-e',entry,'-o',OUT+'/out.bin',w],capture_output=True,text=True,cwd=REPO+'/Engine/Shaders')
    if r.returncode==0: ok[freq]+=1
    else:
        first=[l for l in r.stderr.split('\n') if 'error' in l.lower() or 'E5' in l][:1]
        msg=first[0] if first else r.stderr.strip().split('\n')[-1]
        msg=re.sub(r'^.*?: ','',msg,1)[:150]
        fails.append((file,entry,msg)); errs[re.sub(r'[0-9]+','N',msg)[:90]]+=1
print('compiled:',dict(ok),' failed:',len(fails))
for k,v in errs.most_common(12): print('%3d  %s'%(v,k))
for f in fails[:8]: print('   ',f)
