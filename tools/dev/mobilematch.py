#!/usr/bin/env python3
"""Matches retail's materials and cached shaders to Epic's hand-built mobile shaders (Engine/Shaders/Mobile, the
OpenGL ES 2 path of the 2013 engine), without the engine.

A UT3 material is a graph of expressions compiled to its own Direct3D shaders. The mobile path has one hand-built
shader pair (DefaultVertexShader.msf / DefaultPixelShader.msf) that #defines switch between a fixed set of
features, fed by "mobile" properties its materials carry: a base texture, a normal texture, an emissive and a mask
texture, a specular and an alpha source, a texture transform. UT3's materials have no such properties: this tool
derives them from the graph, as Epic's cooker does for a material without them (the first texture of a diffuse
texture group), but by walking each input of the material, and grades how much of the material that keeps.

  mobilematch.py materials <package or folder>...   one line per material: grade, defines, textures; then totals
  mobilematch.py shaders <shader cache>             the cache's shader types and the hand-built shader each maps to
  mobilematch.py glsl <Mobile.cpp> <EngineClasses.h> <out dir> "<defines>"...
                                                    the GLSL of the hand-built default shader for sets of the
                                                    heuristic's defines, as the 2013 engine's generator writes it
                                                    (its two files are in the 2013 source drop; LIGHTMAP and
                                                    USE_GPU_SKINNING may be added to a set); compile them with
                                                    tools/dev/glslcheck/compile.sh

Grades: exact    every connected input is something the mobile shader has a slot for
        close    the textures fit the slots; arithmetic between them (tints, powers, blends) is dropped
        reduced  more textures than slots (detail and second layers dropped), or values animated by time
        flat     no colour texture found: a constant colour
        screen   the material reads the scene behind it (distortion, depth-biased alpha): drawn without that
"""
import sys, os, collections, re
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from upk import Package
from uprops import props

INPUTS = ['DiffuseColor', 'EmissiveColor', 'SpecularColor', 'SpecularPower', 'Normal', 'Opacity', 'OpacityMask',
          'Distortion', 'CustomLighting', 'TwoSidedLightingMask', 'TwoSidedLightingColor']
SCREEN = {'MaterialExpressionSceneTexture', 'MaterialExpressionDestColor', 'MaterialExpressionDestDepth',
          'MaterialExpressionDepthBiasedAlpha', 'MaterialExpressionDepthBiasedBlend', 'MaterialExpressionSceneDepth',
          'MaterialExpressionDepthBiasBlend', 'MaterialExpressionDepthBiasAlpha', 'MaterialExpressionPixelDepth',
          'MaterialExpressionScreenPosition'}
PLAIN = {'MaterialExpressionTextureSample', 'MaterialExpressionTextureSampleParameter2D', 'MaterialExpressionConstant',
         'MaterialExpressionConstant2Vector', 'MaterialExpressionConstant3Vector', 'MaterialExpressionConstant4Vector',
         'MaterialExpressionVectorParameter', 'MaterialExpressionScalarParameter', 'MaterialExpressionMultiply',
         'MaterialExpressionVertexColor', 'MaterialExpressionTextureCoordinate', 'MaterialExpressionPanner',
         'MaterialExpressionComponentMask', 'MaterialExpressionTextureSampleParameter', 'MaterialExpressionFlipBookSample',
         'MaterialExpressionTextureSampleParameterMovie', 'MaterialExpressionMeshSubUV', 'MaterialExpressionParticleSubUV'}
ANIMATED = {'MaterialExpressionTime', 'MaterialExpressionSine', 'MaterialExpressionCosine'}
SAMPLERS = ('MaterialExpressionTextureSample', 'MaterialExpressionFlipBookSample', 'MaterialExpressionMeshSubUV',
            'MaterialExpressionParticleSubUV')

class World:
    """Textures by full name, from every package read so far (a material's texture may be an import)."""
    def __init__(self): self.tex = {}; self.materials = {}; self.instances = {}
    def texture_kind(self, name):
        t = self.tex.get(name)
        if t is None: return 'unknown'
        if t['cube']: return 'cube'
        comp = t.get('CompressionSettings', 'TC_Default')
        if 'Normalmap' in str(comp) or t.get('LODGroup', '').endswith('NormalMap'): return 'normal'
        if t.get('SRGB', True) is False and 'Specular' in t.get('LODGroup', ''): return 'mask'
        return 'color'

def role_score(world, name, role):
    """What a colour texture is by its group and its name (the engine's rule, UnSimpleMaterial.cpp): content names
    its textures _D, _S, _E, _M and groups specular maps apart."""
    n = name.split('.')[-1].upper(); group = str(world.tex.get(name, {}).get('LODGroup', ''))
    spec_group = group.endswith('Specular')
    diffuse = n.endswith('_D') or '_D_' in n or 'DIFF' in n
    spec = n.endswith('_S') or '_S_' in n or 'SPEC' in n
    emissive = n.endswith('_E') or '_E_' in n or 'EMIS' in n or 'GLOW' in n
    helper = 'CUBE' in n or 'MASK' in n or n.endswith('_M') or 'NOISE' in n or 'DETAIL' in n or 'REFLECT' in n
    if role == 'diffuse': return (100 if diffuse else 0) - (100 if spec or spec_group else 0) - (60 if emissive else 0) - (80 if helper else 0)
    if role == 'specular': return (100 if spec or spec_group else 0) - (60 if diffuse else 0) - (60 if emissive else 0)
    return (100 if emissive else 0) - (60 if spec or spec_group else 0) - (40 if helper else 0)

def best_for_role(world, names, role, exclude=None):
    best = None; best_score = 0
    for n in names:
        if n == exclude: continue
        sc = role_score(world, n, role)
        if best is None or sc > best_score: best, best_score = n, sc
    return best

def expression_class(pk, idx):
    return pk.class_of(pk.exports[idx - 1]) if idx > 0 else 'import'

def walk(pk, idx, cache, out, seen, depth=0):
    """Depth-first over an input's expressions, in property order: (class, properties) of each."""
    if idx <= 0 or idx in seen or depth > 64: return
    seen.add(idx)
    if idx not in cache:
        try: cache[idx] = props(pk, pk.exports[idx - 1])
        except Exception: cache[idx] = {}
    p = cache[idx]; out.append((expression_class(pk, idx), p, idx))
    for k, v in p.items():
        if isinstance(v, dict) and v.get('Expression'): walk(pk, v['Expression'], cache, out, seen, depth + 1)

def analyze(pk, world, name, p):
    cache = {}; chains = {}
    for inp in INPUTS:
        v = p.get(inp); chain = []
        if isinstance(v, dict) and v.get('Expression'): walk(pk, v['Expression'], cache, chain, set())
        chains[inp] = chain
    def textures(chain):
        out = []
        for cls, q, _ in chain:
            if cls.startswith(SAMPLERS) and q.get('Texture'):
                tn = pk.full_name(q['Texture']); out.append((tn, world.texture_kind(tn), cls))
        return out
    def has(chain, classes): return any(cls in classes for cls, _, _ in chain)
    unlit = p.get('LightingModel', 'MLM_Phong') == 'MLM_Unlit'
    blend = p.get('BlendMode', 'BLEND_Opaque')
    colour_chain = chains['EmissiveColor'] if (unlit or not chains['DiffuseColor']) else chains['DiffuseColor']
    def colours(chain): return [t[0] for t in textures(chain) if t[1] in ('color', 'unknown')]
    base = best_for_role(world, colours(colour_chain), 'diffuse')
    if base and role_score(world, base, 'diffuse') < 0:
        named = best_for_role(world, colours(chains['DiffuseColor']) + colours(chains['EmissiveColor']) + colours(chains['SpecularColor']), 'diffuse')
        if named and role_score(world, named, 'diffuse') > 0: base = named
    defines = []; slots = {'base': base}; dropped = 0
    if not unlit: defines.append('USE_LIGHTING')
    normal_tex = [t for t in textures(chains['Normal']) if t[1] in ('normal', 'unknown')]
    if normal_tex and not unlit:
        defines.append('USE_NORMAL_MAPPING'); slots['normal'] = normal_tex[0][0]
    if chains['SpecularColor'] and not unlit:
        defines.append('USE_SPECULAR')
        st = [t[0] for t in textures(chains['SpecularColor'])]
        mask = best_for_role(world, colours(chains['SpecularColor']), 'specular', base)
        if mask: defines.append('SPECMASK_MASK_TEXTURE_RGB'); slots['mask'] = mask
        elif st: defines.append('SPECMASK_LUMINANCE')
        else: defines.append('SPECMASK_CONSTANT')
    if chains['EmissiveColor'] and not unlit and chains['DiffuseColor']:
        defines.append('USE_EMISSIVE')
        et = [t[0] for t in textures(chains['EmissiveColor']) if t[1] != 'normal']
        emissive = best_for_role(world, colours(chains['EmissiveColor']), 'emissive', base)
        if emissive: defines.append('EMISSIVE_COLOR_SOURCE_EMISSIVE_TEXTURE'); slots['emissive'] = emissive
        elif et: defines.append('EMISSIVE_COLOR_SOURCE_BASE_TEXTURE')
        else: defines.append('EMISSIVE_COLOR_SOURCE_CONSTANT')
    alpha_chain = chains['OpacityMask'] if blend == 'BLEND_Masked' else chains['Opacity']
    if blend != 'BLEND_Opaque':
        defines.append({'BLEND_Masked': 'ALPHAKILL', 'BLEND_Translucent': 'BLEND_TRANSLUCENT', 'BLEND_Additive': 'BLEND_ADDITIVE',
                        'BLEND_Modulate': 'BLEND_MODULATE'}.get(blend, blend))
        at = [t[0] for t in textures(alpha_chain)]
        if at and at[0] == base: defines.append('ALPHA_VALUE_SOURCE_DIFFUSE_ALPHA')
        elif at:
            defines.append('ALPHA_VALUE_SOURCE_MASK_RED')
            if slots.get('mask') not in (None, at[0]): dropped += 1
            slots.setdefault('mask', at[0])
        elif has(alpha_chain, {'MaterialExpressionVertexColor'}): defines.append('ALPHA_VALUE_SOURCE_VERTEX_COLOR')
        else: defines.append('ALPHA_VALUE_SOURCE_CONSTANT')
    if has(colour_chain, {'MaterialExpressionVertexColor'}): defines.append('USE_VERTEX_COLOR_MULTIPLY')
    if has(colour_chain, {'MaterialExpressionPanner', 'MaterialExpressionRotator'}) or any(
            cls == 'MaterialExpressionTextureCoordinate' and (q.get('Tiling', 1.0) != 1.0 or q.get('UTiling', 1.0) != 1.0) for cls, q, _ in colour_chain):
        defines.append('USE_BASE_TEX_COORD_XFORM')
    everything = [e for c in chains.values() for e in c]
    if any(t[1] == 'cube' for c in chains.values() for t in textures(c)) or has(everything, {'MaterialExpressionReflectionVector'}):
        defines.append('USE_ENVIRONMENT_MAPPING')
    if has(everything, {'MaterialExpressionBumpOffset'}): defines.append('USE_BUMP_OFFSET')
    if p.get('TwoSided'): defines.append('TWO_SIDED')
    used = set(v for v in slots.values() if v)
    all_tex = set(t[0] for c in chains.values() for t in textures(c))
    dropped += len(all_tex - used)
    classes = set(cls for cls, _, _ in everything)
    if classes & SCREEN or chains['Distortion']: grade = 'screen'
    elif base is None: grade = 'flat'; defines.append('USE_UNIFORM_COLOR_MULTIPLY')
    elif dropped or classes & ANIMATED and 'USE_BASE_TEX_COORD_XFORM' not in defines: grade = 'reduced'
    elif classes - PLAIN: grade = 'close'
    else: grade = 'exact'
    return dict(name=name, grade=grade, defines=defines, slots=slots, dropped=dropped, classes=classes, unlit=unlit, blend=blend,
                nodes=len(set(i for _, _, i in everything)))

def read_package(path, world):
    try: pk = Package(path)
    except Exception as ex:
        print(f'# {path}: {ex}', file=sys.stderr); return
    mats = []
    for i, e in enumerate(pk.exports):
        cls = pk.class_of(e)
        if cls in ('Texture2D', 'TextureCube', 'TextureRenderTarget2D', 'TextureMovie', 'TextureFlipBook', 'ScriptedTexture', 'TextureRenderTargetCube'):
            name = pk.full_name(i + 1)
            if name not in world.tex:
                try: q = props(pk, e)
                except Exception: q = {}
                world.tex[name] = dict(cube='Cube' in cls, SRGB=q.get('SRGB', True), CompressionSettings=q.get('CompressionSettings', 'TC_Default'),
                                       LODGroup=q.get('LODGroup', 'TEXTUREGROUP_World'))
        elif cls == 'Material': mats.append((i, e))
        elif cls == 'MaterialInstanceConstant':
            name = pk.full_name(i + 1)
            if name not in world.instances:
                try: q = props(pk, e)
                except Exception: q = {}
                world.instances[name] = pk.full_name(q['Parent']) if q.get('Parent') else None
    # materials after the package's textures, so that their kinds are known
    for i, e in mats:
        name = pk.full_name(i + 1)
        if name in world.materials: continue
        try: world.materials[name] = analyze(pk, world, name, props(pk, e))
        except Exception as ex: world.materials[name] = dict(name=name, grade='unread', defines=[], slots={}, dropped=0, classes=set(), nodes=0, unlit=False, blend='?')

def materials(paths):
    files = []
    for p in paths:
        if os.path.isdir(p):
            for root, _, names in os.walk(p):
                files += [os.path.join(root, n) for n in names if n.lower().endswith(('.upk', '.ut3'))]
        else: files.append(p)
    world = World()
    for n, f in enumerate(sorted(files)):
        read_package(f, world)
        if n % 50 == 49: print(f'# {n + 1}/{len(files)} packages, {len(world.materials)} materials', file=sys.stderr)
    for m in sorted(world.materials.values(), key=lambda m: m['name']):
        slots = ' '.join(f"{k}={v.split('.')[-1]}" for k, v in m['slots'].items() if v)
        print(f"{m['grade']:<8} {m['name']}  [{' '.join(m['defines'])}]  {slots}  nodes={m['nodes']} dropped_textures={m['dropped']}")
    total = len(world.materials); grades = collections.Counter(m['grade'] for m in world.materials.values())
    print(f"\n{total} materials in {len(files)} packages, {len(world.tex)} textures, {len(world.instances)} material instances")
    for g in ('exact', 'close', 'reduced', 'flat', 'screen', 'unread'):
        print(f"  {g:<8} {grades.get(g, 0):>5}  {100.0 * grades.get(g, 0) / max(total, 1):5.1f}%")
    parents = collections.Counter()
    for inst, parent in world.instances.items():
        g = world.materials.get(parent, {}).get('grade') if parent else None
        if g is None and parent in world.instances: g = 'instance of an instance'
        parents[g or 'parent not read'] += 1
    print("material instances by their parent's grade: " + ', '.join(f"{k} {v}" for k, v in parents.most_common()))
    defs = collections.Counter(d for m in world.materials.values() for d in m['defines'])
    print("defines: " + ', '.join(f"{k} {v}" for k, v in defs.most_common()))
    combos = collections.Counter(' '.join(sorted(m['defines'])) for m in world.materials.values())
    print(f"{len(combos)} different sets of defines (the mobile shader's variants these materials need); the ten most used:")
    for k, v in combos.most_common(10): print(f"  {v:>5}  {k}")
    lost = collections.Counter(c.replace('MaterialExpression', '') for m in world.materials.values() if m['grade'] in ('close', 'reduced') for c in m['classes'] - PLAIN)
    print("expressions the mobile shader has no slot for, by materials that use them: " + ', '.join(f"{k} {v}" for k, v in lost.most_common(25)))

# Shader types of the Direct3D cache -> the hand-built shader that does that job (None: the mobile path has no such pass)
SHADER_RULES = [
    (r'^TBasePass(Vertex|Pixel)Shader.*(Sphere|LinearHalfspace|Constant)DensityPolicy', None, 'base pass inside a fog volume: the mobile path fogs by height or distance in the base shader'),
    (r'^TBasePassVertexShader', 'DefaultVertexShader.msf', 'base pass; the light map policy becomes USE_LIGHTMAP / USE_VERTEX_LIGHTMAP / USE_DIRECTIONAL_LIGHTMAP'),
    (r'^TBasePassPixelShader', 'DefaultPixelShader.msf', 'base pass; SkyLight becomes USE_DYNAMIC_SKY_LIGHT'),
    (r'^TLight(Vertex|Pixel)Shader', None, 'one pass per dynamic light: the mobile path lights with one directional light inside the base shader (USE_DYNAMIC_DIRECTIONAL_LIGHT)'),
    (r'^(TDepthOnly|FDepthOnly|FShadowDepth|FHitProxy|FVelocity)', 'DefaultVertexShader.msf + DefaultPixelShader.msf (DEPTH_ONLY / SHADOW_DEPTH_ONLY)', 'position only; velocity has no mobile use'),
    (r'^TShadowProjection|^FShadowProjection|^TModShadowProjection|^FModShadow', 'ShadowProjectionVertexShader.msf / ShadowProjectionPixelShader.msf', 'projected mod shadows'),
    (r'^TFilter', 'Filter1/4/16VertexShader.msf / PixelShader.msf', 'separable blur'),
    (r'^TDOFAndBloomGather|^FDOFAndBloom|^FBloom|^TBloomGather', 'DOFAndBloomGather*.msf, DOFGather*.msf', 'bloom and depth of field gather'),
    (r'^FUberPostProcess|^TUberPostProcess', 'UberPostProcess*.msf / MobileUberPostProcess*.msf', 'bloom, depth of field and tone blend'),
    (r'^FGammaCorrection', 'GammaCorrection*.msf', 'gamma'),
    (r'^FLUTBlender|^FColorGrading', 'LUTBlender*.msf', 'colour grading table'),
    (r'^FLightShaft|^TLightShaft', 'LightShaft*.msf', 'light shafts'),
    (r'^FSimpleElement|^FOneColor|^FScreen|^FElement|^FBatchedElement|^FSimple', 'Simple*.msf', 'canvas, lines and the HUD'),
    (r'^FDistanceFieldFont|^FDistanceField', 'DistanceFieldFontPixelShader.msf', 'distance field fonts'),
    (r'^TDistortion|^FDistortion', None, 'distortion reads the scene: not in the mobile path'),
    (r'^T?Fog|^THeightFog|^FHeightFog|^FFogVolume', None, 'fog passes: the mobile path fogs in the base shader (USE_HEIGHT_FOG / USE_GRADIENT_FOG)'),
    (r'TextureDensity|LightMapDensity', None, 'editor view mode'),
    (r'BranchingPCF|PCF.*QualityShaderName|^(High|Medium|Low)QualityShaderName|ModShadowVolume|ShadowVolume|ShadowProjection|ShadowDepth', 'ShadowProjectionVertexShader.msf / ShadowProjectionPixelShader.msf', 'shadow projection variants (filter qualities, shadow volumes): one mobile shader'),
    (r'MotionBlur|ShaderComplexity|OcclusionQuery|LDRExtract|Bink|Ambient|Translucency|Downsample|Resolve|Restore|Copy|SceneColor', None, 'passes the mobile path does not have (motion blur, occlusion queries, view modes, movie conversion)'),
]

def shaders(path):
    import shadercache
    counts = collections.Counter(s.type for s in shadercache.load(path)[4])
    rows = collections.OrderedDict(); unmatched = collections.Counter()
    for typ, n in counts.most_common():
        for pat, target, note in SHADER_RULES:
            if re.search(pat, typ):
                rows.setdefault((target, note), [0, 0]); rows[(target, note)][0] += n; rows[(target, note)][1] += 1; break
        else: unmatched[typ] += n
    total = sum(counts.values()); covered = sum(v[0] for (t, _), v in rows.items() if t)
    for (target, note), (n, types) in sorted(rows.items(), key=lambda kv: -kv[1][0]):
        print(f"{n:>6} shaders of {types:>3} types -> {target or '(no pass)'}: {note}")
    print(f"{sum(unmatched.values()):>6} shaders of {len(unmatched)} types without a rule: " + ', '.join(f"{k} {v}" for k, v in unmatched.most_common(30)))
    print(f"{total} shaders of {len(counts)} types; {covered} map to a hand-built shader, {total - covered - sum(unmatched.values())} to no pass")

# The heuristic's defines -> the names Epic's generator (ES2ShaderSourceFromKeys, Mobile.cpp of the 2013 engine) writes.
def generator_values(defines, enums):
    d = set(defines); v = {}
    lit = 'USE_LIGHTING' in d
    v['USE_DYNAMIC_DIRECTIONAL_LIGHT'] = v['USE_DYNAMIC_SKY_LIGHT'] = int(lit and 'LIGHTMAP' not in d)
    v['USE_LIGHTMAP'] = int(lit and 'LIGHTMAP' in d)
    v['USE_NORMAL_MAPPING'] = int('USE_NORMAL_MAPPING' in d)
    if 'USE_SPECULAR' in d:
        v['USE_SPECULAR'] = 1; v['USE_PIXEL_SPECULAR' if 'USE_NORMAL_MAPPING' in d else 'USE_VERTEX_SPECULAR'] = 1
        v['SPECULAR_MASK'] = next((enums[n] for n in ('MSM_MaskTextureRGB', 'MSM_Luminance', 'MSM_Constant')
                                   if {'MSM_MaskTextureRGB': 'SPECMASK_MASK_TEXTURE_RGB', 'MSM_Luminance': 'SPECMASK_LUMINANCE', 'MSM_Constant': 'SPECMASK_CONSTANT'}[n] in d), 0)
    if 'USE_EMISSIVE' in d:
        v['USE_EMISSIVE'] = 1
        v['EMISSIVE_COLOR_SOURCE'] = enums['MECS_EmissiveTexture'] if 'EMISSIVE_COLOR_SOURCE_EMISSIVE_TEXTURE' in d else enums['MECS_BaseTexture'] if 'EMISSIVE_COLOR_SOURCE_BASE_TEXTURE' in d else enums['MECS_Constant']
    v['USE_ALPHAKILL'] = int('ALPHAKILL' in d)
    blended = bool(d & {'BLEND_TRANSLUCENT', 'BLEND_ADDITIVE', 'BLEND_MODULATE', 'ALPHAKILL'})
    v['USE_OPACITY_MULTIPLIER'] = int(blended); v['USE_PREMULTIPLIED_OPACITY'] = int('BLEND_ADDITIVE' in d)
    v['ALPHA_VALUE_SOURCE'] = enums['MAVS_MaskTextureRed'] if 'ALPHA_VALUE_SOURCE_MASK_RED' in d else enums['MAVS_DiffuseTextureAlpha']
    for n in ('USE_VERTEX_COLOR_MULTIPLY', 'USE_UNIFORM_COLOR_MULTIPLY', 'USE_BASE_TEX_COORD_XFORM', 'USE_ENVIRONMENT_MAPPING', 'USE_BUMP_OFFSET', 'USE_GPU_SKINNING'):
        v[n] = int(n in d)
    v.update({'PREPROCESS_ALPHAKILL': 1, 'SUPPORTS_DISCARD': 1, 'PREPROCESS_DERIVATIVES': 1, 'USE_DERIVATIVES': 1, 'MAX_BONES': 75, 'MAX_BONE_WEIGHTS': 4,
              'DEFAULT_LOD_BIAS': '0.00', 'WINDOWS': 0, 'ANDROID': 0, 'FLASH': 0, 'NGP': 0, 'IPHONE': 0})
    return v

def glsl(mobile_cpp, classes_h, shader_dir, out_dir, define_sets):
    """Writes the vertex and pixel shader Epic's generator would make for each set of the heuristic's defines:
    the #define block of ES2ShaderSourceFromKeys (its names and order read from Mobile.cpp, enum values from
    EngineClasses.h), then Prefix_Common, the stage's prefix and DefaultVertexShader/DefaultPixelShader."""
    enums = {m.group(1): int(m.group(2)) for m in re.finditer(r'\b(M[A-Z]+_\w+|SSA_\w+)\s*=\s*(\d+)\s*,', open(classes_h, encoding='latin-1').read())}
    src = open(mobile_cpp, encoding='latin-1').read().replace('\r', '')
    a = src.index('UBOOL ES2ShaderSourceFromKeys('); body = src[a:src.index('\n}\n', a)]
    helper = src[src.index('static void CreateValueSourceDefines'):a]
    value_sources = re.findall(r'#define %s(_\w+) %d\\r\\n"\), \*InPrefix, \(INT\)(\w+)', helper)
    entries = []                                      # (name, fixed value or None)
    for m in re.finditer(r'#define (\w+)\s+(%d|%0\.2f)\\r\\n"\s*\)\s*,\s*([^;]*);|CreateValueSourceDefines\(\s*DefinesString,\s*TEXT\("(\w+)"\)', body):
        if m.group(4):
            entries += [(m.group(4) + suffix, enums.get(en, 0)) for suffix, en in value_sources] + [(m.group(4), None)]
            continue
        name, expr = m.group(1), m.group(3).strip()
        e = re.match(r'\(INT\)\s*(\w+)\s*\)$', expr); n = re.match(r'(\d+)\s*\)$', expr)
        entries.append((name, enums.get(e.group(1), 0) if e else int(n.group(1)) if n else None))
    def read(n): return open(os.path.join(shader_dir, n), encoding='latin-1').read()
    common, vprefix, pprefix = read('Prefix_Common.msf'), read('Prefix_VertexShader.msf'), read('Prefix_PixelShader.msf')
    vbody, pbody = read('DefaultVertexShader.msf'), read('DefaultPixelShader.msf')
    os.makedirs(out_dir, exist_ok=True)
    for i, defines in enumerate(define_sets):
        values = generator_values(defines.split(), enums); seen = set(); lines = []
        for name, fixed in entries:
            if name in seen: continue
            seen.add(name); lines.append(f"#define {name} {values.get(name, fixed if fixed is not None else 0)}")
        block = '\n'.join(lines) + '\n'
        vdefs = '#define DEFINE_DEFAULT_PRECISION 1\n#ifdef DEFINE_DEFAULT_PRECISION\nprecision highp float;\n#endif\n'
        pdefs = '#define DEFINE_DEFAULT_PRECISION 1\n#ifdef DEFINE_DEFAULT_PRECISION\nprecision mediump float;\n#endif\n'
        open(os.path.join(out_dir, f'{i:02d}.vert'), 'w').write(f"// {defines}\n{block}{vdefs}#line 1000\n{common}\n#line 2000\n{vprefix}\n#line 10000\n{vbody}")
        open(os.path.join(out_dir, f'{i:02d}.frag'), 'w').write(f"// {defines}\n#extension GL_OES_standard_derivatives : enable\n{block}{pdefs}#line 1000\n{common}\n#line 2000\n{pprefix}\n#line 10000\n{pbody}")
    print(f"{len(define_sets)} shader pairs in {out_dir} ({len(seen)} defines each)")

if __name__ == '__main__':
    if len(sys.argv) > 5 and sys.argv[1] == 'glsl':
        glsl(sys.argv[2], sys.argv[3], os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../Engine/Shaders/Mobile'), sys.argv[4], sys.argv[5:]); sys.exit(0)

    if len(sys.argv) < 3 or sys.argv[1] not in ('materials', 'shaders'): sys.exit(__doc__)
    materials(sys.argv[2:]) if sys.argv[1] == 'materials' else shaders(sys.argv[2])
