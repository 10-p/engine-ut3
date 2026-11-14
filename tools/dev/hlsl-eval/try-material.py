#!/usr/bin/env python3
"""Tries vkd3d's HLSL compiler on the engine's material shaders: a small textured material written into the
material template, each mesh shader file's entry points, over the common vertex factories."""
import re, subprocess, glob, os, collections, shutil, sys
REPO='/home/ion/WorkUT3/engine-ut3'; V='/home/ion/WorkUT3/external/vkd3d-build/vkd3d-compiler'; OUT='/home/ion/WorkUT3/.cache/vkd3d-eval'
S=REPO+'/Engine/Shaders'; T=OUT+'/tree'
os.makedirs(T,exist_ok=True)
for f in glob.glob(S+'/*.usf'):
    d=T+'/'+os.path.basename(f)
    if not os.path.lexists(d): os.symlink(f,d)
tex='tex2D(Texture2D_0,Parameters.TexCoords[0].xy)'
tmpl=open(S+'/MaterialTemplate.usf',encoding='latin-1').read()
args=(1,'float4 UniformVector_0;\r\nfloat4 UniformScalar_0;\r\nsampler2D Texture2D_0;\r\nsampler2D Texture2D_1;\r\nsampler2D Texture2D_2;\r\n',
 '(tex2D(Texture2D_1,Parameters.TexCoords[0].xy).xyz * 2.0 - 1.0)','(UniformVector_0.rgb * tex2D(Texture2D_2,Parameters.TexCoords[0].xy).a)',
 tex+'.rgb','('+tex+'.a * UniformVector_0.rgb)','UniformScalar_0.x','1.00000000',tex+'.a','0.33330','float2(0.0,0.0)','float3(0.0,0.0,0.0)','float3(0.0,0.0,0.0)')
for p in ('Material.usf',):
    if os.path.lexists(T+'/'+p): os.remove(T+'/'+p)
open(T+'/Material.usf','w',encoding='latin-1').write(tmpl % args)
types=set()
for f in glob.glob(REPO+'/Source/Engine/Src/*.cpp')+glob.glob(REPO+'/Source/Engine/Inc/*.h'):
    t=open(f,encoding='latin-1').read()
    for m in re.finditer(r'IMPLEMENT_\w*SHADER_TYPE\w*\(\s*[^,]*,\s*([^,]+),\s*TEXT\("(\w+)"\)\s*,\s*TEXT\("(\w+)"\)\s*,\s*(SF_\w+)',t):
        types.add((m.group(2),m.group(3),m.group(4)))
factories=sys.argv[1:] or ['LocalVertexFactory','GpuSkinVertexFactory','ParticleSpriteVertexFactory','TerrainVertexFactory']
ok=collections.Counter(); errs=collections.Counter(); fails=[]
for vf in factories:
    if os.path.lexists(T+'/VertexFactory.usf'): os.remove(T+'/VertexFactory.usf')
    open(T+'/VertexFactory.usf','w',encoding='latin-1').write(open(S+'/'+vf+'.usf',encoding='latin-1').read().replace('[isolate]',''))
    for file,entry,freq in sorted(types):
        path=S+'/'+file+'.usf'
        if not os.path.exists(path): continue
        src=open(path,encoding='latin-1').read()
        if 'Material.usf' not in src and 'VertexFactory.usf' not in src and 'Common.usf' in src and 'BasePass' not in file: continue
        ps=freq=='SF_Pixel'
        open(T+'/wrap.hlsl','w').write('#define PIXELSHADER %d\n#define VERTEXSHADER %d\n#define COMPILER_HLSL 1\n#define SUPPORTS_FP_BLENDING 1\n#define COMPILER_SUPPORTS_ATTRIBUTES 0\n#define MATERIALBLENDING_SOLID 1\n#define MATERIAL_LIGHTINGMODEL_PHONG 1\n#define NUM_SAMPLES 4\n#define NUM_SAMPLE_CHUNKS 1\n#define NUM_AXIS_ROTATION_VECTORS 2\n#define NUM_LIGHTMAP_COEFFICIENTS 3\n#include "%s.usf"\n'%(ps,not ps,file))
        r=subprocess.run([V,'--allow-half-globals','-x','hlsl','-b','d3dbc','-p','ps_3_0' if ps else 'vs_3_0','-e',entry,'-o',OUT+'/out.bin','wrap.hlsl'],capture_output=True,text=True,cwd=T)
        if r.returncode==0: ok[vf]+=1
        else:
            first=[l for l in r.stderr.split('\n') if re.search(r'E\d{4}|error',l)][:1]
            msg=first[0] if first else r.stderr.strip().split('\n')[-1]
            msg=re.sub(r'^.*?: ','',msg,count=1)[:170]
            fails.append((vf,file,entry,msg)); errs[re.sub(r'[0-9]+','N',msg)[:100]]+=1
print('compiled:',dict(ok),' failed:',len(fails))
for k,v in errs.most_common(14): print('%3d  %s'%(v,k))
for f in fails[:10]: print('   ',f)
