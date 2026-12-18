#!/usr/bin/env python3
"""The simple renderer's material rules (Source/Engine/Src/UnSimpleMaterial.cpp), on packages, without the engine.

  simplerules.py census <package or folder>... [--with <package or folder>...]
                                                     every material and every instance with static switches: the
                                                     rules that fire per input and the look class, then totals
                                                     by rule, the three counters, the expression classes no rule
                                                     reduces, the mesh programs' features and the look classes
                                                     (--with: packages read for what the others refer to, not
                                                     counted)
  simplerules.py show <package> [name part]          the reduced terms and the rules of the matching materials

The engine walks a material as compiled (static switches follow the permutation; masks pick channels), reduces each
input to a term (a texture's channel or colour times a tint, or a blend of two such terms), classifies the textures it
meets (normal maps and masks are vetoed as colour) and asks an ordered table of rules what the simple programs draw.
This file does the same on the graphs retail's cooked packages keep; the names mirror the C++.
"""
import sys, os, struct, collections, math, zlib
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from upk import Package, R, lzo_decompress
from uprops import props, Reader as _Reader

ME = 'MaterialExpression'
SAMPLES = {'TextureSample', 'TextureSampleParameter2D', 'TextureSampleParameterMovie', 'TextureSampleParameterCube',
           'TextureSampleParameter', 'FlipBookSample', 'MeshSubUV', 'ParticleSubUV', 'DepthBiasBlend'}
SCENE = {'SceneTexture', 'DestColor', 'SceneDepth', 'DestDepth'}
GEOMETRY = {'TextureCoordinate', 'Panner', 'Rotator', 'PixelDepth', 'ScreenPosition', 'CameraVector', 'ReflectionVector',
            'LightVector', 'CameraWorldPosition', 'BumpOffset'}
# classes the material compiler folds into one uniform expression when every input is uniform (MaterialShared.cpp)
FOLDS = {'Add', 'Subtract', 'Multiply', 'Divide', 'DotProduct', 'Clamp', 'ConstantClamp', 'Floor', 'Ceil', 'Frac', 'Abs',
         'Sine', 'Cosine', 'SquareRoot', 'AppendVector', 'OneMinus', 'StaticSwitchParameter'}
UNIFORM_LEAVES = {'Constant', 'Constant2Vector', 'Constant3Vector', 'Constant4Vector', 'ScalarParameter', 'VectorParameter', 'Time', 'MeshEmitterVertexColor'}
RGB, LUM, CH = 4, 5, 'RGBA?L'

class Tex:
    """A texture as a term samples it: its slot (a parameter's name or the texture), the channel read (RGB = colour);
    value: the texture its means are taken of (FTexRead::Value), the instance's for a parameter it sets."""
    def __init__(self, key, texture, channel=RGB, uv=None, value=None, shift=None):
        self.key, self.texture, self.channel, self.uv = key, texture, channel, uv or (0, 1.0, 1.0, False)
        self.value = value or texture
        self.oneminus = False
        self.offset = 0.0   # added to the read (after one minus)
        self.shift = shift or new_shift()   # the coordinates' offsets (FTexRead::Shift and the rest)
    def with_channel(self, c):
        t = Tex(self.key, self.texture, c if self.channel == RGB else self.channel, self.uv, self.value, self.shift); t.oneminus = self.oneminus; t.offset = self.offset; return t
    def followed(self):
        """ShiftFollowed: an offset the programs evaluate whole, constants and a product of live values."""
        return bool(self.shift['live']) and not self.shift['partial']
    def __repr__(self):
        n = self.key[1].split('.')[-1]
        sh = self.shift
        moved = ''
        if sh['mover']:
            # (where a live value moves it: its offset, "+?" for a part the programs cannot evaluate)
            moved = f"+({sh['const'][0]:g},{sh['const'][1]:g})"
            if sh['live']:
                moved += f"+({sh['scale'][0]:g},{sh['scale'][1]:g})" + ''.join(f"*uniform:{i}" + ('' if ch >= 4 else '.' + CH[ch]) for _, i, ch in sh['live'])
            if sh['partial']: moved += '+?'
        return f"{'1-' if self.oneminus else ''}{n}{'' if self.channel == RGB else '.' + CH[self.channel]}" + \
               (f"{self.offset:+g}" if self.offset else '') + \
               (f"x{self.uv[1]:g},{self.uv[2]:g}" if self.uv[1:3] != (1.0, 1.0) else '') + ('@1' if self.uv[0] else '') + ('~' if self.uv[3] else '') + moved

def new_shift():
    """No offset: constants (u, v), the live product's constants and live values, partial, the first live value met,
    animated (the time, a panner or a rotator in it)."""
    return dict(const=[0.0, 0.0], scale=[0.0, 0.0], live=[], partial=False, mover=None, animated=False)

def leading_mask(mask):
    """LeadingMask: one channel, or the first channels in order."""
    return len(mask) == 1 or mask in ('RG', 'RGB', 'RGBA')

class Term:
    """What an input reduces to: tex x tint (constant x live uniforms) [x vertex colour] [x a mask's channel], a blend
    of two terms, or a flat colour; flags for the scene, a rim (fresnel), a reflected cube."""
    def __init__(self):
        self.tex = None; self.mask = None; self.const = [1.0, 1.0, 1.0, 1.0]; self.live = []; self.vcol = None
        self.blend = None; self.scene = False; self.depthfade = False; self.fresnel = False; self.cube = None
        self.zero = False; self.geometry = False; self.unknown = False; self.dropped = []; self.default = None
        self.viewdep = False   # times something that changes with the view's direction: fainter than it reads
        self.timesdropped = False   # times a texture it does not draw: its brightest channel capped at 1
        self.scenepow = False   # the scene raised to a power: a factor read from the scene itself
        self.plusscene = False   # plus the scene itself: the scene times one more than its factor
    def copy(self):
        t = Term(); t.__dict__.update({k: (list(v) if isinstance(v, list) else v) for k, v in self.__dict__.items()}); return t
    @property
    def flat(self): return self.tex is None and self.blend is None and not self.scene and not self.geometry and self.vcol is None
    def __repr__(self):
        if self.zero: return '0'
        parts = []
        if self.blend: parts.append(f"blend({self.blend[0]!r}, {self.blend[1]!r}, {self.blend[2]})")
        if self.tex: parts.append(repr(self.tex))
        if self.mask: parts.append('mask ' + repr(self.mask))
        if self.const != [1.0, 1.0, 1.0, 1.0]: parts.append('(' + ','.join(f'{c:.3g}' for c in self.const) + ')')
        for l in self.live: parts.append(f"{l[0]}:{l[1]}{'' if l[2] == RGB else '.' + CH[l[2]]}")
        if self.vcol is not None: parts.append('vcol' + ('' if self.vcol == RGB else '.' + CH[self.vcol]))
        if self.scene: parts.append('SCENE^power' if self.scenepow else 'SCENE')
        if self.depthfade: parts.append('depthfade')
        if self.fresnel: parts.append('fresnel')
        if self.cube: parts.append('cube ' + repr(self.cube))
        if self.geometry: parts.append('geometry')
        if self.viewdep: parts.append('view-dependent')
        if self.timesdropped: parts.append('capped')
        if self.unknown: parts.append('unknown')
        return (' x '.join(parts) or '1') + (' + SCENE' if self.plusscene else '')

def zero_term(): t = Term(); t.zero = True; t.const = [0.0] * 4; return t

class Material:
    """One material as compiled: its graph, the static switches and masks of a permutation, the textures it meets."""
    def __init__(self, world, pk, idx, switches=None, masks=None, texture_values=None):
        self.world, self.pk, self.idx = world, pk, idx
        self.p = props(pk, pk.exports[idx - 1]); self.cache = {}
        self.switches = switches or {}; self.masks = masks or {}; self.texture_values = texture_values or {}
        self.normal_keys = set(); self.rgb_keys = set(); self.channel_keys = set(); self.classes = collections.Counter()
        self.unreduced = collections.Counter(); self.vetoes = collections.Counter()

    def expr(self, idx):
        if idx not in self.cache:
            try: self.cache[idx] = (self.pk.class_of(self.pk.exports[idx - 1]).replace(ME, ''), props(self.pk, self.pk.exports[idx - 1]))
            except Exception: self.cache[idx] = ('?', {})
        return self.cache[idx]

    def follow(self, inp):
        """(expression index, mask) of an input; static switches are followed here, as the compiler follows them."""
        if not isinstance(inp, dict) or not inp.get('Expression') or inp['Expression'] <= 0: return 0, None
        mask = ''.join(c for c in "RGBA" if inp.get('Mask' + c)) if inp.get('Mask') else None
        return inp['Expression'], mask

    def switch_value(self, p):
        name = p.get('ParameterName')
        return self.switches[name] if name in self.switches else bool(p.get('DefaultValue', False))

    # ---- uniform subtrees (what the compiler folds into UniformScalar_<n> / UniformVector_<n>)
    def uniform(self, idx, depth=0):
        """Whether an expression compiles to a uniform expression by itself; 'live' when a parameter or time is in it."""
        if idx <= 0 or depth > 40: return None
        cls, p = self.expr(idx)
        if cls in ('ScalarParameter', 'VectorParameter', 'Time', 'MeshEmitterVertexColor'): return 'live'
        if cls.startswith('Constant') and cls != 'ConstantClamp': return 'const'
        if cls == 'StaticSwitchParameter':
            e, _ = self.follow(p.get('A') if self.switch_value(p) else p.get('B'))
            return self.uniform(e, depth + 1)
        if cls not in FOLDS: return None
        kinds = []
        for k, v in p.items():
            if isinstance(v, dict) and 'Expression' in v and v.get('Expression'):
                if v.get('Mask'): return None                      # (a channel of an input is a code chunk)
                u = self.uniform(v['Expression'], depth + 1)
                if u is None: return None
                kinds.append(u)
        if not kinds: return None
        return 'live' if 'live' in kinds else 'const'

    def specular_power(self):
        """The specular power as compiled: a uniform input's value (a parameter's default), else Epic's 15."""
        e, _ = self.follow(self.p.get('SpecularPower'))
        if e and self.uniform(e): return max(self.evaluate(e)[0], 0.0001)
        return 15.0

    def width(self, idx, depth=0):
        """How many components a uniform subtree has (the compiler's type)."""
        if idx <= 0 or depth > 40: return 1
        cls, p = self.expr(idx)
        if cls == 'Constant2Vector': return 2
        if cls == 'Constant3Vector': return 3
        if cls in ('Constant4Vector', 'VectorParameter', 'MeshEmitterVertexColor'): return 4
        if cls == 'StaticSwitchParameter': return self.width(self.follow(p.get('A') if self.switch_value(p) else p.get('B'))[0], depth + 1)
        if cls in ('DotProduct', 'Sine', 'Cosine', 'SquareRoot'): return 1
        if cls == 'AppendVector':
            return min(4, self.width(self.follow(p.get('A'))[0], depth + 1) + self.width(self.follow(p.get('B'))[0], depth + 1))
        if cls in FOLDS:
            return max([1] + [self.width(v['Expression'], depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression')])
        return 1

    def evaluate(self, idx, depth=0, defaults=False):
        """A uniform or flat subtree's value with the parameters' defaults (four components); defaults: the expressions'
        own defaults, as the engine's Evaluate takes them, not an instance's values."""
        if idx <= 0 or depth > 40: return [0.0] * 4
        cls, p = self.expr(idx)
        def inp(name, default=0.0):
            e, m = self.follow(p.get(name))
            if not e: return [default] * 4
            v = self.evaluate(e, depth + 1, defaults)
            return select_value(v, m)
        if cls == 'Constant': return [p.get('R', 0.0)] * 4
        if cls == 'Constant2Vector': return [p.get('R', 0.0), p.get('G', 0.0), 0.0, 0.0]
        if cls == 'Constant3Vector': return [p.get('R', 0.0), p.get('G', 0.0), p.get('B', 0.0), 0.0]
        if cls == 'Constant4Vector': return [p.get('R', 0.0), p.get('G', 0.0), p.get('B', 0.0), p.get('A', 0.0)]
        if cls == 'ScalarParameter': return [p.get('DefaultValue', 0.0) if defaults else self.world.scalar_value(self, p)] * 4
        if cls == 'VectorParameter': return list(p.get('DefaultValue', (0.0, 0.0, 0.0, 0.0)) if defaults else self.world.vector_value(self, p))
        if cls == 'MeshEmitterVertexColor': return [1.0] * 4       # (a vector parameter the emitter sets, white by default)
        if cls == 'Time': return [0.0] * 4
        if cls == 'StaticSwitchParameter': return inp('A' if self.switch_value(p) else 'B')
        a = inp('A'); b = inp('B')
        if cls == 'Add': return [x + y for x, y in zip(a, b)]
        if cls == 'Subtract': return [x - y for x, y in zip(a, b)]
        if cls == 'Multiply': return [x * y for x, y in zip(a, b)]
        if cls == 'Divide': return [x / (y if abs(y) > 1e-8 else 1e-8) for x, y in zip(a, b)]
        if cls == 'OneMinus': return [1.0 - x for x in inp('Input')]
        if cls == 'DotProduct': d = sum(x * y for x, y in zip(a[:3], b[:3])); return [d] * 4
        if cls in ('Clamp', 'ConstantClamp'):
            x = inp('Input'); lo = [p.get('Min', 0.0)] * 4 if cls == 'ConstantClamp' else inp('Min', 0.0); hi = [p.get('Max', 1.0)] * 4 if cls == 'ConstantClamp' else inp('Max', 1.0)
            return [min(max(v, l), h) for v, l, h in zip(x, lo, hi)]
        if cls in ('Floor', 'Ceil', 'Frac', 'Abs', 'SquareRoot', 'Sine', 'Cosine'):
            x = inp('Input')
            f = {'Floor': math.floor, 'Ceil': math.ceil, 'Frac': lambda v: v - math.floor(v), 'Abs': abs,
                 'SquareRoot': lambda v: math.sqrt(max(v, 0.0)), 'Sine': math.sin, 'Cosine': math.cos}[cls]
            return [f(v) for v in x]
        if cls == 'AppendVector': return (a[:1] + b)[:4] if True else a
        return [0.5] * 4

    def scale_of(self, t):
        """ScaleOf: a term's constants times its live values at their defaults (one for those that read the time)."""
        k = list(t.const[:3])
        for _, idx, ch in t.live:
            if self.reads_time(idx): continue
            x = self.evaluate(idx, defaults=True)
            k = [c * (x[ch] if ch < 4 else x[i]) for i, c in enumerate(k)]
        return k

    # ---- the reducer: one rule per expression class
    def reduce(self, inp, role, depth=0):
        e, m = self.follow(inp)
        if not e: return None
        return select(self.reduce_expression(e, role, depth), m)

    def reduce_expression(self, idx, role, depth=0):
        if depth > 48: t = Term(); t.unknown = True; return t
        cls, p = self.expr(idx)
        self.classes[cls] += 1
        u = self.uniform(idx)
        if u is not None:
            t = Term(); t.const = self.evaluate(idx); t.default = list(t.const)
            if u == 'live': t.live = [('uniform', idx, RGB)]; t.const = [1.0] * 4
            if u == 'const' and all(abs(c) < 1e-6 for c in t.const[:3]): t.zero = True
            return t
        r = lambda name, role2=None: self.reduce(p.get(name), role2 or role, depth + 1)
        if cls in SAMPLES:
            return self.sample(idx, cls, p, role, depth)
        if cls == 'StaticSwitchParameter': return r('A' if self.switch_value(p) else 'B') or zero_term()
        if cls == 'StaticComponentMaskParameter':
            name = p.get('ParameterName'); mk = self.masks.get(name) or tuple(p.get('Default' + c, False) for c in "RGBA")
            return select(r('Input') or zero_term(), ''.join(c for c, on in zip("RGBA", mk) if on))
        if cls == 'ComponentMask':
            return select(r('Input') or zero_term(), ''.join(c for c in "RGBA" if p.get(c)))
        if cls == 'Multiply': return multiply(r('A'), r('B'), role)
        if cls == 'Add': return add(r('A'), r('B'), off=self.zero_by_default, light=self.drawn_light if role in ('diffuse', 'emissive', 'glow') else None,
                                    scale=self.scale_of)
        if cls == 'Subtract':
            a, b = r('A'), r('B')
            if a is not None and a.flat and not a.live and all(abs(c - 1.0) < 1e-6 for c in a.const[:3]): return oneminus(b, self)
            return add(a, b, prefer_first=True, off=self.zero_by_default)
        if cls == 'Divide':
            a, b = r('A'), r('B')
            if b is not None and b.flat and not b.live: a = a.copy() if a else zero_term(); a.const = [x / (y if abs(y) > 1e-6 else 1.0) for x, y in zip(a.const, b.const)]; return a
            return a or zero_term()
        if cls == 'LinearInterpolate': return self.lerp(p, role, depth)
        if cls == 'OneMinus': return oneminus(r('Input'), self)
        if cls == 'Desaturation':
            # (fully desaturated, by default or by a constant: the luminance; else the colour)
            t = r('Input'); percent = r('Percent')
            if t is None: return zero_term()
            if percent is None or (percent.flat and not percent.live and percent.const[0] >= 0.5):
                t = t.copy()
                if t.tex is not None and t.tex.channel == RGB: t.tex = t.tex.with_channel(LUM)
                lum = t.const[0] * 0.3 + t.const[1] * 0.59 + t.const[2] * 0.11
                t.const = [lum, lum, lum, t.const[3]]
            return t
        if cls in ('Clamp', 'ConstantClamp'):
            # (a constant between constant bounds is the clamped value; else the input, unless it is a modulation)
            t = r('Input')
            if t is None: return zero_term()
            if cls == 'ConstantClamp': lo, hi = p.get('Min', 0.0), p.get('Max', 1.0)
            else:
                lo_t = r('Min') if p.get('Min') else None; hi_t = r('Max') if p.get('Max') else None
                lo = lo_t.const[0] if lo_t is not None and lo_t.flat and not lo_t.live else -1e30
                hi = hi_t.const[0] if hi_t is not None and hi_t.flat and not hi_t.live else 1e30
            colour = role in ('diffuse', 'emissive', 'glow'); past = False
            if (colour or role in ('alpha', 'opacity')) and lo > -1e29 and hi < 1e29 and t.tex is not None and t.blend is None and \
                    read_seen(t.tex) and (t.mask is None or read_seen(t.mask)) and \
                    t.cube is None and t.vcol is None and not (t.scene or t.geometry or t.unknown or t.viewdep or t.fresnel or t.depthfade):
                # (the read's mean as the material's arithmetic sees it, times its mask's and its scale: its constants
                # and live values at their defaults)
                k = self.scale_of(t); mean = read_shader_mean(t.tex); mm = read_shader_mean(t.mask)[0] if t.mask is not None else 1.0
                span = hi - lo; scaled = [c * x * mm for c, x in zip(k, mean)]
                at = all(v <= lo or v >= hi for v in scaled)
                far = all(v <= lo - span or v >= hi + span for v in scaled)
                past = max(abs(x) for x in k) >= 4.0 * span and ((role == 'diffuse' and lo <= 0.0) or (colour and lo > 0.0 and at) or far)
            if t.flat and not t.live:
                t = t.copy(); t.const = [min(max(c, lo), hi) for c in t.const]; t.zero = all(abs(c) < 1e-6 for c in t.const[:3])
            elif past:
                # (a read scaled at least four times the bounds' span, at its mean: a diffuse colour's down to zero, which
                # the programs cannot clamp and would draw saturated; a colour's held above zero where its mean holds it
                # at a bound (else a modulation drawn as one, below); any other where its mean lies a span past a bound,
                # at that bound almost everywhere (an emissive's shape, a factor or an opacity, which the programs
                # clamp themselves, otherwise stay))
                flat = Term(); flat.const = [min(max(v, lo), hi) for v in scaled]; flat.const.append(flat.const[0])
                flat.zero = all(abs(c) < 1e-6 for c in flat.const[:3]); flat.dropped.append(repr(t) + ' at its mean, clamped')
                return flat
            elif role in ('diffuse', 'emissive', 'glow') and lo > 0.0 and (t.tex is not None or t.mask is not None) and \
                    t.blend is None and t.vcol is None and not (t.scene or t.depthfade or t.fresnel or t.geometry or t.viewdep):
                # (a texture's term held above zero in a colour modulates it, it draws no shape: one, within the bounds;
                # unclamped, its constants would overshoot)
                flat = Term(); flat.const = [min(max(1.0, lo), hi)] * 4; flat.dropped.append(repr(t))
                return flat
            return t
        if cls in ('Power', 'Floor', 'Ceil', 'Frac', 'Abs', 'SquareRoot'):
            # (the texture stays what the input shows; the scene raised to a power other than one is marked)
            t = r('Base' if cls == 'Power' else 'Input')
            if t is not None and t.scene and cls in ('Power', 'SquareRoot'):
                x = r('Exponent') if cls == 'Power' else None
                one = cls == 'Power' and (x is None or (x.flat and not x.live and abs(x.const[0] - 1.0) < 1e-4))
                if not one: t = t.copy(); t.scenepow = True
            return t if t is not None else zero_term()
        if cls == 'AppendVector': return r('A') or zero_term()
        if cls == 'If':
            return dominant([r('AGreaterThanB'), r('AEqualsB'), r('ALessThanB')], role)
        if cls == 'Fresnel': t = Term(); t.fresnel = True; t.const = [0.5] * 4; return t
        if cls == 'VertexColor': t = Term(); t.vcol = RGB; return t
        if cls in SCENE: t = Term(); t.scene = True; return t
        if cls == 'DepthBiasedAlpha':
            t = r('Alpha') or Term(); t = t.copy(); t.depthfade = True; return t
        if cls == 'DepthBiasedBlend':
            t = r('RGB') or Term(); t = t.copy(); t.depthfade = True; return t
        if cls in GEOMETRY: t = Term(); t.geometry = True; t.viewdep = cls in ('CameraVector', 'ReflectionVector', 'LightVector'); return t
        # anything else: the dominant texture of its inputs
        self.unreduced[cls] += 1
        subs = [self.reduce(v, role, depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression')]
        # (of a position or a direction it is one too: a dot product with the camera vector is no colour)
        if any(x is not None and x.geometry for x in subs):
            t = Term(); t.geometry = True; t.viewdep = any(x is not None and (x.viewdep or x.fresnel) for x in subs); t.dropped.append(cls); return t
        t = dominant(subs, role)
        if t is None: t = Term(); t.unknown = True; t.const = [0.5] * 4
        t = t.copy(); t.dropped.append(cls); return t

    def lerp(self, p, role, depth):
        a = self.reduce(p.get('A'), role, depth + 1) or zero_term()
        b = self.reduce(p.get('B'), role, depth + 1) or zero_term()
        alpha = self.reduce(p.get('Alpha'), 'alpha', depth + 1)
        if alpha is None: return a
        alpha = select(alpha, 'R')                          # (a scalar input takes a vector's first channel)
        steady = not alpha.viewdep or alpha.fresnel   # (a factor of the view's direction is no constant; a rim's is low)
        if alpha.flat and not alpha.live and steady:
            if not alpha.fresnel: return b if alpha.const[0] >= 0.5 else a
            # (a rim's factor: the branch the score likes, marked as changing with the view)
            pick = (a if score(a, role) >= score(b, role) else b).copy(); pick.viewdep = True
            return pick
        if a.zero: return multiply(b, alpha, role)
        if b.zero: return multiply(a, oneminus(alpha, self), role)
        if alpha.flat and steady:
            # (a factor of parameters that is 0 or 1 by default: the term it picks, as most draws see it)
            d = self.default_value(alpha)
            if d <= 0.001 or d >= 0.999:
                pick = (a if d <= 0.001 else b).copy(); pick.dropped.append(f'blend by {alpha!r} ({d:g} by default)'); return pick
        if alpha.tex is not None and alpha.blend is None and alpha.tex.channel != RGB and not alpha.live and alpha.vcol is None \
                and not alpha.geometry and not alpha.fresnel and not alpha.viewdep and 0.0 <= alpha.const[0] <= 0.5:
            # (a texture's channel times constants that never reach a half: the first term, which always weighs more)
            pick = a.copy(); pick.dropped.append(f'blend by {alpha!r} (at most {alpha.const[0]:g})'); return pick
        t = Term()
        if alpha.flat and steady: t.blend = (a, b, ('uniform', alpha))
        elif alpha.flat: t.blend = (a, b, ('computed', alpha))
        elif alpha.tex is not None and alpha.blend is None: t.blend = (a, b, ('texture', alpha))
        elif alpha.vcol is not None and alpha.tex is None: t.blend = (a, b, ('vertex', alpha))
        else:
            t.blend = (a, b, ('computed', alpha))
        return t

    def reads_time(self, idx, depth=0):
        """Whether an expression reads the time."""
        if idx <= 0 or depth > 40: return False
        cls, p = self.expr(idx)
        if cls == 'Time': return True
        return any(self.reads_time(v['Expression'], depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression'))

    def zero_by_default(self, t):
        """Whether a parameter scales the term by zero by default: a colour the material adds only when it is set."""
        for _, idx, ch in t.live:
            v = self.evaluate(idx)
            zero = abs(v[ch]) < 1e-6 if ch < 4 else all(abs(x) < 1e-6 for x in v[:3])
            if zero and not self.reads_time(idx): return True
        return False

    def default_value(self, t):
        """A flat term's first component with the parameters' defaults."""
        v = t.const[0]
        for _, idx, ch in t.live: v *= self.evaluate(idx)[0 if ch == RGB else ch]
        return v

    def drawn_light(self, t):
        """A term's mean light as the programs draw it, in luminance: its constant times its live values' defaults (one
        for those that read the time or are zero by default: a value the game sets), its brightest component at most one
        where the programs cap it (a term that follows the view or is times a texture they do not draw), times its
        texture's mean colour or its channel's mean, and its mask's mean; none for a normal map's read, None (not known)
        for a read of a texture not seen. A blend: its brighter branch."""
        if t is None or t.zero: return 0.0
        if t.blend:
            ls = [self.drawn_light(t.blend[0]), self.drawn_light(t.blend[1])]
            return None if None in ls else max(ls)
        v = list(t.const[:3])
        for _, idx, ch in t.live:
            if self.reads_time(idx): continue
            x = self.evaluate(idx)
            if (abs(x[ch]) < 1e-6) if ch < 4 else all(abs(y) < 1e-6 for y in x[:3]): continue
            v = [c * (x[ch] if ch < 4 else x[k]) for k, c in enumerate(v)]
        if t.viewdep or t.fresnel or t.timesdropped:
            top = max(v)
            if top > 1.0: v = [c / top for c in v]
        read = [1.0] * 3
        colour = t.tex if t.tex is not None else t.cube
        # (a normal map is no colour: the veto leaves nothing of the term's own)
        if colour is not None and classify(self, colour) == 'normal': return 0.0
        for x in (colour, t.mask):
            # (a texture not seen: its light is not known)
            if x is not None and texture_mean(x.value) is None and not (x.channel == 3 and texture_content(_WORLD, x.value)): return None
        if colour is not None and colour.channel == RGB:
            read = [(1.0 - x if colour.oneminus else x) + colour.offset for x in texture_mean(colour.value)]
        elif colour is not None: read = [read_mean(colour)] * 3
        mask = read_mean(t.mask) if t.mask is not None else 1.0
        return sum(w * max(c * r * mask, 0.0) for w, c, r in zip((0.3, 0.59, 0.11), v, read))

    def sample(self, idx, cls, p, role, depth):
        texture = p.get('Texture', 0)
        tname = self.pk.full_name(texture) if texture else ''
        name = p.get('ParameterName')
        key = ('param', name) if name and cls != 'TextureSample' else ('tex', tname)
        actual = self.world.texture_key(self.texture_values[name] if name in self.texture_values else tname)
        info = self.world.texture(actual) or self.world.texture(tname) or {}
        shift = new_shift()
        uv = self.coordinates(p.get('Coordinates'), depth, shift)
        t = Term()
        if not texture and not name: t.unknown = True; t.const = [0.5] * 4; return t
        if info.get('cube') or cls == 'TextureSampleParameterCube':
            t.cube = Tex(key, tname, RGB, uv, actual, shift)
            t.cube.reflection = self.reads_reflection(p.get('Coordinates'))
            return t
        t.tex = Tex(key, tname, RGB, uv, actual, shift)
        if cls == 'DepthBiasBlend': t.depthfade = True
        # (a look-up by the view's direction, a rim or a side light by the view-space normal, follows the view)
        t.viewdep = self.reads_view(self.follow(p.get('Coordinates'))[0])
        return t

    def reads_reflection(self, inp):
        """Whether a cube's coordinates are the reflection vector, perhaps scaled by constants."""
        e, _ = self.follow(inp)
        for _ in range(16):
            if not e: return False
            cls, p = self.expr(e)
            if cls == 'ReflectionVector': return True
            if cls == 'StaticSwitchParameter': e, _ = self.follow(p.get('A') if self.switch_value(p) else p.get('B')); continue
            if cls == 'Multiply':
                a, _ = self.follow(p.get('A')); b, _ = self.follow(p.get('B'))
                ua, ub = bool(self.uniform(a)) if a else False, bool(self.uniform(b)) if b else False
                if ua != ub: e = b if ua else a; continue
            return False
        return False

    def reads_view(self, idx, depth=0):
        """Whether an expression reads the view's direction: the camera or reflection vector, a transform to view space."""
        if not idx or depth > 24: return False
        cls, p = self.expr(idx)
        if cls in ('CameraVector', 'ReflectionVector'): return True
        if cls == 'Transform' and p.get('TransformType') == 'TRANSFORM_View': return True
        if cls == 'StaticSwitchParameter': return self.reads_view(self.follow(p.get('A') if self.switch_value(p) else p.get('B'))[0], depth + 1)
        return any(self.reads_view(v['Expression'], depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression'))

    def coordinates(self, inp, depth, shift=None):
        """(texture coordinate index, U tiling, V tiling, moving) of a sample's coordinates; the offsets of sums on the
        way to them go into shift (AddShift)."""
        e, _ = self.follow(inp)
        tiling = [1.0, 1.0]; moving = False; index = 0
        sh = shift if shift is not None else new_shift()
        for _ in range(16):
            if not e: break
            cls, p = self.expr(e)
            if cls == 'TextureCoordinate':
                index = p.get('CoordinateIndex', 0); tiling[0] *= p.get('UTiling', 1.0); tiling[1] *= p.get('VTiling', 1.0)
                # (an offset of a set the programs read as the first is not theirs to follow)
                if index > 1 and (sh['const'] != [0.0, 0.0] or sh['live'] or sh['mover']): sh['partial'] = True
                if index > 1: index, moving = 0, True   # (other sets are taken as the first, moving)
                break
            if cls in ('Panner', 'Rotator'): moving = True; e, _ = self.follow(p.get('Coordinate')); continue
            if cls == 'BumpOffset': e, _ = self.follow(p.get('Coordinate')); continue
            if cls == 'StaticSwitchParameter': e, _ = self.follow(p.get('A') if self.switch_value(p) else p.get('B')); continue
            if cls == 'Multiply':
                a, _ = self.follow(p.get('A')); b, _ = self.follow(p.get('B'))
                ua, ub = self.uniform(a) if a else None, self.uniform(b) if b else None
                if ua and not ub: v = self.evaluate(a); tiling = [tiling[0] * v[0], tiling[1] * v[1]]; e = b; continue
                if ub and not ua: v = self.evaluate(b); tiling = [tiling[0] * v[0], tiling[1] * v[1]]; e = a; continue
            if cls == 'Add':
                # (a sum's side that reaches the texture's coordinates is the read's; the other is an offset)
                a, _ = self.follow(p.get('A')); b, _ = self.follow(p.get('B'))
                ra, rb = self.reaches_coordinate(a), self.reaches_coordinate(b)
                if ra != rb:
                    self.add_shift(sh, p.get('B') if ra else p.get('A'), 1.0, tiling)
                    moving = True; e = a if ra else b; continue
                if a and self.expr(a)[0] in ('TextureCoordinate', 'Panner', 'Rotator', 'Multiply'): moving = True; sh['partial'] = True; e = a; continue
                if b and self.expr(b)[0] in ('TextureCoordinate', 'Panner', 'Rotator', 'Multiply'): moving = True; sh['partial'] = True; e = b; continue
            # (coordinates the walk does not follow to a set: an offset met on the way is no longer the read's)
            moving = moving or cls not in ('TextureCoordinate',); sh['partial'] = True
            break
        return (index, tiling[0], tiling[1], moving)

    def add_shift(self, sh, inp, sign, tiling, depth=0):
        """AddShift: a sum's side that reaches no coordinate set, added to the read's offset times the tiling outside the
        sum (sign -1: a subtracted side): sums and differences of constants and of one product of live values."""
        e, m = self.follow(inp)
        if not e: return
        if sh['mover'] is None: sh['mover'] = self.find_mover(e)
        sh['animated'] = sh['animated'] or self.animates(e)
        if depth > 8: sh['partial'] = True; return
        cls, p = self.expr(e)
        if not m and self.uniform(e) is None and cls in ('Add', 'Subtract'):
            self.add_shift(sh, p.get('A'), sign, tiling, depth + 1)
            self.add_shift(sh, p.get('B'), sign if cls == 'Add' else -sign, tiling, depth + 1)
            return
        if not self.shift_reducible(inp): sh['partial'] = True; return
        # (the walk's own record of what it could not reduce is the material's, not the offset's)
        saved = collections.Counter(self.unreduced)
        t = self.reduce(inp, 'alpha')
        self.unreduced = saved
        if t is None or t.zero: return
        if not t.flat or t.unknown or t.fresnel or t.viewdep or t.depthfade or t.timesdropped or t.dropped or t.mask is not None or t.cube is not None:
            sh['partial'] = True; return
        if not t.live:
            sh['const'][0] += sign * t.const[0] * tiling[0]; sh['const'][1] += sign * t.const[1] * tiling[1]; return
        if sh['live'] or len(t.live) > 2: sh['partial'] = True; return   # (two products of live values do not make one)
        sh['live'] = list(t.live); sh['scale'] = [sign * t.const[0] * tiling[0], sign * t.const[1] * tiling[1]]

    def animates(self, idx, depth=0):
        """Animates: the time, a panner or a rotator in a subtree (a texture's read's coordinates included)."""
        if not idx or idx <= 0 or depth > 24: return False
        cls, p = self.expr(idx)
        if cls in ('Time', 'Panner', 'Rotator'): return True
        if cls == 'StaticSwitchParameter': return self.animates(self.follow(p.get('A') if self.switch_value(p) else p.get('B'))[0], depth + 1)
        return any(self.animates(v['Expression'], depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression'))

    def find_mover(self, idx, depth=0):
        """FindMover: the first live value in a subtree, a parameter or a mesh emitter's colour (the time is none)."""
        if not idx or idx <= 0 or depth > 24: return None
        cls, p = self.expr(idx)
        if cls in SAMPLES: return None
        if cls in ('ScalarParameter', 'VectorParameter', 'MeshEmitterVertexColor'): return idx
        if cls == 'StaticSwitchParameter': return self.find_mover(self.follow(p.get('A') if self.switch_value(p) else p.get('B'))[0], depth + 1)
        for v in p.values():
            if isinstance(v, dict) and v.get('Expression'):
                found = self.find_mover(v['Expression'], depth + 1)
                if found: return found
        return None

    def shift_reducible(self, inp, depth=0):
        """ShiftReducible: constants and live values (not the time), folded subtrees, products, static switches and masks of
        one channel or of the first ones."""
        e, m = self.follow(inp)
        if not e or depth > 24: return not e
        if m and not leading_mask(m): return False
        if self.reads_time(e): return False
        if self.uniform(e) is not None: return True
        cls, p = self.expr(e)
        if cls == 'Multiply': return self.shift_reducible(p.get('A'), depth + 1) and self.shift_reducible(p.get('B'), depth + 1)
        if cls == 'StaticSwitchParameter': return self.shift_reducible(p.get('A') if self.switch_value(p) else p.get('B'), depth + 1)
        if cls == 'ComponentMask': return leading_mask(''.join(c for c in 'RGBA' if p.get(c))) and self.shift_reducible(p.get('Input'), depth + 1)
        if cls == 'StaticComponentMaskParameter':
            name = p.get('ParameterName'); mk = self.masks.get(name) or tuple(p.get('Default' + c, False) for c in "RGBA")
            return leading_mask(''.join(c for c, on in zip("RGBA", mk) if on)) and self.shift_reducible(p.get('Input'), depth + 1)
        return False

    def reaches_coordinate(self, idx, depth=0):
        """Whether a subtree reads a set of texture coordinates (a coordinate expression, or a panner or rotator, which
        read the first set by default); a texture's read is a value, its coordinates its own."""
        if not idx or idx <= 0 or depth > 24: return False
        cls, p = self.expr(idx)
        if cls in SAMPLES: return False
        if cls in ('TextureCoordinate', 'Panner', 'Rotator'): return True
        if cls == 'StaticSwitchParameter': return self.reaches_coordinate(self.follow(p.get('A') if self.switch_value(p) else p.get('B'))[0], depth + 1)
        return any(self.reaches_coordinate(v['Expression'], depth + 1) for v in p.values() if isinstance(v, dict) and v.get('Expression'))

    def find_team(self, inp, role, shown, depth=0):
        """A texture's channel times a colour parameter, reached from the input through sums and blends' terms only, whose
        parameter the shown colour does not carry: (the channel's term, the parameter times its constants), else None."""
        e, mask = self.follow(inp)
        if not e or depth > 24 or (mask and len(mask) == 1): return None
        cls, p = self.expr(e)
        if cls == 'StaticSwitchParameter': return self.find_team(p.get('A') if self.switch_value(p) else p.get('B'), role, shown, depth + 1)
        if cls in ('Add', 'LinearInterpolate'):
            return self.find_team(p.get('A'), role, shown, depth + 1) or self.find_team(p.get('B'), role, shown, depth + 1)
        if cls != 'Multiply' or self.uniform(e) is not None: return None
        sides = [p.get('A'), p.get('B')]
        for k in (0, 1):
            ce, cm = self.follow(sides[1 - k])
            if not ce or (cm and len(cm) == 1) or self.uniform(ce) != 'live' or self.width(ce) < 3 or carries(shown, ce): continue
            t = self.reduce(sides[k], role, depth + 1)
            if t is not None and t.tex is not None and t.tex.channel < RGB and t.blend is None and not t.live and t.mask is None \
                    and t.cube is None and t.vcol is None and not (t.scene or t.geometry or t.fresnel or t.viewdep or t.unknown or t.zero) \
                    and classify(self, t.tex) != 'normal':
                colour = Term(); colour.live = [('uniform', ce, RGB)]; colour.const = list(t.const)
                return t, colour
        return None

def select_value(v, mask):
    if not mask or mask in ('RGB', 'RGBA'): return v
    if len(mask) == 1: return [v[CH.index(mask)]] * 4
    return [v[CH.index(c)] for c in mask] + [0.0] * (4 - len(mask))

def select(t, mask):
    """A term's channel: one channel of a texture is a mask, of a colour a component (two or more keep the colour)."""
    if t is None or not mask or len(mask) > 1: return t
    c = CH.index(mask); t = t.copy()
    if t.tex: t.tex = t.tex.with_channel(c)
    t.const = [t.const[c]] * 4
    t.live = [(k, i, c if ch == RGB else ch) for k, i, ch in t.live]
    if t.vcol is not None: t.vcol = c if t.vcol == RGB else t.vcol
    if t.blend: t.blend = (select(t.blend[0], mask), select(t.blend[1], mask), t.blend[2])
    return t

def score(t, role):
    """How much a term is the input's colour: a texture's colour over a channel, over a flat colour; names weigh little."""
    if t is None or t.zero: return -1
    if role == 'glow': role = 'emissive'
    if t.blend: return max(score(t.blend[0], role), score(t.blend[1], role))
    if t.scene and t.tex is None: return 0
    if t.tex is not None:
        s = 60 if t.tex.channel == RGB else 30
        n = t.tex.texture.split('.')[-1].upper()
        if role in ('diffuse', 'emissive'):
            if role == 'diffuse' and (n.endswith('_D') or 'DIFF' in n): s += 5
            if role == 'emissive' and (n.endswith('_E') or 'EMIS' in n or 'GLOW' in n): s += 5
            if 'MASK' in n or n.endswith('_M') or 'NOISE' in n: s -= 5
        return s
    if t.cube: return 25
    if t.live: return 20
    if t.vcol is not None: return 15
    if t.fresnel: return 8
    if t.geometry or t.unknown: return 2
    return 10

def laid_out(t):
    """A colour texture laid out as the mesh's coordinates are: not repeated, stretched or moved over it (a detail is)."""
    return t.tex is not None and t.tex.channel == RGB and t.blend is None and t.tex.uv[1:3] == (1.0, 1.0) and not t.tex.uv[3]

def dominant(terms, role):
    """The term with the best score; of two colours of one score, one laid out as the mesh is."""
    terms = [t for t in terms if t is not None]
    if not terms: return None
    best = None
    for t in terms:
        if best is None or score(t, role) > score(best, role) or (score(t, role) == score(best, role) and best.tex is not None
                and best.tex.channel == RGB and laid_out(t) and not laid_out(best)): best = t
    best = best.copy(); best.dropped += [repr(t) for t in terms if t is not best and not t.zero and score(t, role) > 2]
    return best

def fold(into, other, role='diffuse'):
    """into x other, other being flat or a channel: tints multiply, a channel of another texture masks (in a glow, a
    colour texture too, by its luminance: a glow is where every factor is lit). A position's or a direction's term is
    dropped with what scales it (a fade by distance is about one)."""
    into = into.copy()
    if not other.geometry:
        into.const = [x * y for x, y in zip(into.const, other.const)]
        into.live = into.live + other.live
    if other.vcol is not None and into.vcol is None: into.vcol = other.vcol
    into.fresnel = into.fresnel or other.fresnel; into.depthfade = into.depthfade or other.depthfade
    into.scene = into.scene or other.scene
    into.scenepow = into.scenepow or other.scenepow
    into.viewdep = into.viewdep or other.viewdep or other.fresnel
    into.timesdropped = into.timesdropped or other.timesdropped or other.mask is not None
    if other.tex is not None:
        if into.mask is None and other.tex.channel != RGB: into.mask = other.tex
        elif into.mask is None and role == 'glow': into.mask = other.tex.with_channel(LUM)
        elif role == 'opacity':
            # (an opacity's read the programs do not draw: at its mean, its brightness still at most full)
            mean = opacity_read_mean(other.tex)
            into.const = [c * mean for c in into.const]
            into.dropped.append('x ' + repr(other.tex) + ' at its mean'); into.timesdropped = True
        else: into.dropped.append('x ' + repr(other.tex)); into.timesdropped = True
    if other.cube is not None and into.cube is None and into.tex is None: into.cube = other.cube
    elif other.cube is not None:
        # (a cube the term does not draw: its mean colour, as a cube's colour without its reflection is drawn)
        mean = texture_mean(other.cube.value) or [0.5] * 3
        into.const = [c * m for c, m in zip(into.const[:3], mean)] + into.const[3:]; into.dropped.append('x cube ' + repr(other.cube) + ' at its mean')
    if other.mask is not None and role == 'opacity':
        mean = opacity_read_mean(other.mask)
        into.const = [c * mean for c in into.const]
        into.dropped.append('x mask ' + repr(other.mask) + ' at its mean')
    elif other.mask is not None: into.dropped.append('x mask ' + repr(other.mask))
    into.dropped += other.dropped
    return into

def multiply(a, b, role='diffuse'):
    """a x b: the texture that is more the input's colour stays, the other term tints or masks it."""
    if a is None: return b
    if b is None: return a
    # (a product of the scene plus a term is no longer the scene times one more than a factor)
    if a.plusscene or b.plusscene: a = a.copy(); a.plusscene = False; b = b.copy(); b.plusscene = False
    if a.zero or b.zero: return zero_term()
    for t, by in ((a, b), (b, a)):
        if t.blend and not by.blend:
            g = gated_branch(t, by)
            if g is None: return blend_map(t, lambda x: multiply(x, by, role))
            d = multiply(g, by, role).copy(); d.dropped.append(f'blend by {t.blend[2][1]!r} times its factor'); return d
    if a.blend and b.blend: return dominant([a, b], role)
    if b.tex is not None and (a.tex is None or stays(b, a, role)): a, b = b, a
    return fold(a, b, role)

def gated_branch(t, by):
    """A blend by a texture's channel times that same channel: its second term (its first, where one of the two is one
    minus the channel), as where the channel is lit the blend is that term; else None."""
    a, b, (kind, f) = t.blend
    if kind != 'texture' or f is None or f.tex is None or f.blend or f.tex.channel >= RGB: return None
    g = by.tex if by.tex is not None and by.tex.channel < RGB else by.mask
    if g is None or (g.key, g.channel, g.uv, g.offset) != (f.tex.key, f.tex.channel, f.tex.uv, f.tex.offset): return None
    return b if g.oneminus == f.tex.oneminus else a

def stays(b, a, role):
    """Whether b's texture, rather than a's, stays in a x b: in a glow, of two colours or two channels a still picture
    before a moving one (the moving one gates it in time: blinks, sweeps); of two colours of one score, one laid out as
    the mesh's coordinates are before one repeated or moved over it (a detail); else the higher score."""
    if role == 'glow' and a.tex.uv[3] != b.tex.uv[3] and (a.tex.channel == RGB) == (b.tex.channel == RGB): return a.tex.uv[3]
    if a.tex.channel == RGB and b.tex.channel == RGB and laid_out(a) != laid_out(b) and score(b, role) == score(a, role): return laid_out(b)
    return score(b, role) > score(a, role)

def carries(t, idx):
    """Whether a term, or a blend's terms and factor, carries the live value of an expression."""
    if t is None: return False
    if any(i == idx for _, i, _ in t.live): return True
    return bool(t.blend) and (carries(t.blend[0], idx) or carries(t.blend[1], idx) or carries(t.blend[2][1], idx))

def blend_map(t, f):
    t = t.copy(); a, b, factor = t.blend; t.blend = (f(a), f(b), factor); return t

def plain_scene(t):
    """The scene alone: no texture, tint, live value, vertex colour or power."""
    return t.scene and t.tex is None and t.mask is None and t.cube is None and not t.blend and not t.live and t.vcol is None \
        and not t.scenepow and not t.plusscene and not (t.depthfade or t.fresnel or t.geometry) and all(abs(c - 1.0) < 1e-4 for c in t.const[:3])

def offset_constant(k):
    """A constant an offset can carry: constants only, not zero."""
    return k is not None and not k.zero and k.flat and not k.live and k.cube is None and k.mask is None and not k.unknown \
        and not k.fresnel and not k.viewdep and not k.depthfade and max(k.const[:3]) > 1e-4

def offset_channel(c):
    """A texture's channel times constants, nothing else: the read an offset goes on."""
    return c is not None and not c.zero and c.tex is not None and c.tex.channel != RGB and c.blend is None and not c.live \
        and c.mask is None and c.cube is None and c.vcol is None and not (c.scene or c.geometry or c.fresnel or c.viewdep
        or c.unknown or c.depthfade) and max(c.const[:3]) > 1e-4

def opacity_read_mean(t):
    """OpacityReadMean: an opacity's read's mean, a colour read by its red channel."""
    return read_mean(t.with_channel(0) if t.channel == RGB else t)

def read_seen(t):
    """ReadSeen: whether the 2D texture a read takes its mean of was seen (and is no normal map)."""
    c = texture_content(_WORLD, t.value) if _WORLD else None
    return bool(c and not c[1])

def read_shader_mean(t):
    """ReadShaderMean: a seen read's mean as the material's arithmetic sees it, an sRGB texture's colour decoded (its
    alpha as stored), per channel for a colour read; its one minus and offset taken."""
    if t.channel == 3: v = [read_mean(t)] * 3; return v
    c = texture_content(_WORLD, t.value) if _WORLD else None
    lin = c[3] if c and not c[1] else [0.5] * 3
    v = lin if t.channel == RGB else [lin[0] * 0.3 + lin[1] * 0.59 + lin[2] * 0.11] * 3 if t.channel == LUM else [lin[t.channel]] * 3
    return [(1.0 - x if t.oneminus else x) + t.offset for x in v]

def read_mean(t):
    """A read's mean value as the texture was seen (a half where it was not), its one minus and offset taken."""
    mean = texture_mean(t.value)
    v = 0.5
    if mean and t.channel < 3: v = mean[t.channel]
    elif mean and t.channel == LUM: v = mean[0] * 0.3 + mean[1] * 0.59 + mean[2] * 0.11
    elif t.channel == 3:
        c = texture_content(_WORLD, t.value) if _WORLD else None
        if c and not c[1]: v = c[2]
    return (1.0 - v if t.oneminus else v) + t.offset

def offset_sum(k, c):
    """k + c x ch, k a constant and c a channel's term: (ch + b) x t, b = lum(k) / lum(c) and t = (k + c x mean) / (mean + b),
    which keeps the sum's mean colour and its contrast in luminance (k in proportion to c: ch + b times c)."""
    m = read_mean(c.tex)
    klum = k.const[0] * 0.3 + k.const[1] * 0.59 + k.const[2] * 0.11
    clum = c.const[0] * 0.3 + c.const[1] * 0.59 + c.const[2] * 0.11
    b = klum / clum if clum > 1e-4 else 0.0
    if clum <= 1e-4 or m + b < 1e-3:
        # (no luminance to carry the constant: k plus c at its mean, flat)
        t = k.copy()
        t.const = [x + y * m for x, y in zip(k.const[:3], c.const[:3])] + k.const[3:]
        t.dropped.append(repr(c) + ' at its mean')
        return t
    t = c.copy(); t.tex = t.tex.with_channel(t.tex.channel); t.tex.offset += b; t.dropped += k.dropped
    t.const = [(x + y * m) / (m + b) for x, y in zip(k.const[:3], c.const[:3])] + c.const[3:]
    # (k in proportion to c: c's own constants, not their rounding)
    if all(abs(x - y) <= 1e-5 * max(1.0, abs(y)) for x, y in zip(t.const[:3], c.const[:3])): t.const = list(c.const)
    return t

def constants_term(t):
    """IsConstantsTerm: a term of constants and live values alone: no read, cube, blend, scene, direction or fade."""
    return t.flat and t.cube is None and not (t.unknown or t.fresnel or t.viewdep or t.depthfade)

def add(a, b, prefer_first=False, off=lambda t: False, light=None, scale=None):
    """a + b: a term zero by default adds nothing; the scene added to a term that reads it is that term plus the scene;
    the scene added to a colour leaves the colour (flagged); a flat term plus a direction follows the view; a colour's
    term drawn dark for the programs' cap gives way to a texture's term that carries its light (light: the
    material's drawn_light, for a colour's sums); a term that follows the view gives way to one that does not; a blend
    takes it in each branch; a constant plus a texture's channel is that channel offset (offset_sum); else the dominant
    one."""
    if a is None or a.zero: return b
    if b is None or b.zero: return a
    a_off, b_off = not prefer_first and off(a), off(b)
    if a_off != b_off:
        d = (b if a_off else a).copy(); d.dropped.append(repr(a if a_off else b)); return d
    # (the scene plus a term that reads it: the scene times one more than that term's factor)
    if plain_scene(a) and b.scene and not b.blend and not b.plusscene: o = b.copy(); o.plusscene = True; return o
    if plain_scene(b) and a.scene and not a.blend and not a.plusscene: o = a.copy(); o.plusscene = True; return o
    if a.scene and a.tex is None and a.blend is None: o = b.copy(); o.scene = True; o.scenepow = o.scenepow or a.scenepow; return o
    if b.scene and b.tex is None and b.blend is None: o = a.copy(); o.scene = True; o.scenepow = o.scenepow or b.scenepow; return o
    # (a flat term plus a direction's: the flat one, following the view as the direction does)
    if a.geometry != b.geometry and (b if a.geometry else a).flat:
        g, o = (a, b) if a.geometry else (b, a)
        o = o.copy(); o.viewdep = o.viewdep or g.viewdep; return o
    offset_pair = (offset_constant(a) and offset_channel(b)) or (offset_constant(b) and offset_channel(a))
    if light is not None and not prefer_first and not a.blend and not b.blend and not a.geometry and not b.geometry and not offset_pair:
        # (of a colour's two terms, one the programs draw dark, under a twentieth of full light, for the cap they put
        # on it (its constant capped for a texture they do not draw) gives way to a texture's term that carries four
        # times its light, both textures seen: drawn alone it would be black where the sum glows)
        la, lb = light(a), light(b)
        known = la is not None and lb is not None
        keep, gone = (a, b) if known and la >= lb else (b, a)
        if known and min(la, lb) < 0.05 and max(la, lb) > 4.0 * min(la, lb) and (keep.tex is not None or keep.cube is not None) and gone.timesdropped:
            d = keep.copy(); d.dropped.append(repr(gone)); return d
    # (of two terms, one that follows the view gives way to one that does not: a rim or a side light added to a glow;
    # a subtraction keeps its first term, as what it takes away is never drawn alone)
    if a.viewdep != b.viewdep and not a.geometry and not b.geometry and score(a if b.viewdep else b, 'diffuse') > 2:
        keep_a = b.viewdep or prefer_first
        d = (a if keep_a else b).copy(); d.dropped.append(repr(b if keep_a else a)); return d
    # (a blend plus a term: each branch plus it)
    if a.blend and not b.blend: return blend_map(a, lambda x: add(x, b, prefer_first, off, light, scale))
    if b.blend and not a.blend: return blend_map(b, lambda x: add(a, x, prefer_first, off, light, scale))
    # (a constant plus a texture's channel: the channel read offset by that constant, or, where the constant is the
    # larger part, the constant plus the channel at its mean)
    if not prefer_first:
        for k, c in ((a, b), (b, a)):
            if offset_constant(k) and offset_channel(c): return offset_sum(k, c)
    if prefer_first and score(a, 'diffuse') >= score(b, 'diffuse') - 20: d = a.copy(); d.dropped.append(repr(b)); return d
    if light is not None and scale is not None and constants_term(a) and constants_term(b) and (not a.live or not b.live):
        # (a colour's two terms of constants and live values, one of constants alone that carries at least the other's
        # light: their sum, the other's live values at their defaults)
        fixed, other = (a, b) if not a.live else (b, a)
        lf, lo = light(fixed), light(other)
        if lf is not None and lo is not None and lf >= lo:
            k = scale(other); d = fixed.copy(); d.const = [c + x for c, x in zip(d.const[:3], k)] + d.const[3:]
            d.zero = False; d.dropped.append(repr(other) + ' at its defaults'); return d
    return dominant([a, b], 'diffuse')

def oneminus(t, m=None):
    if t is None: return None
    t = t.copy()
    if t.flat and not t.live: t.const = [1.0 - c for c in t.const]; t.zero = all(abs(c) < 1e-6 for c in t.const[:3]); return t
    if t.tex is not None:
        # (one minus (read + offset) is one minus the read, less the offset; one minus k times a read is k times one
        # minus the read, less one less 1/k: k, the constants and live values at their defaults, stays outside)
        k = m.scale_of(t) if m is not None else [1.0] * 3
        scaled = t.mask is None and abs(k[0]) > 1e-4 and abs(k[0] - 1.0) > 1e-4 and \
            abs(k[1] - k[0]) <= 1e-3 * abs(k[0]) and abs(k[2] - k[0]) <= 1e-3 * abs(k[0])
        t.tex = t.tex.with_channel(t.tex.channel); t.tex.oneminus = not t.tex.oneminus
        t.tex.offset = -t.tex.offset + (1.0 / k[0] - 1.0 if scaled else 0.0)
    return t

# ---------------------------------------------------------------------------------------------------------------
# The world: textures and parameters across packages

_WORLD = None

class World:
    """The textures' settings and where each material and instance is (its file and export) over every package; the
    packages themselves are read one at a time, and only the last few are kept."""
    def __init__(self):
        global _WORLD
        self.tex = {}; self.instances = {}; self.materials = {}; self.open = collections.OrderedDict()
        _WORLD = self
    def texture(self, name): return self.tex.get(name)
    def key(self, table, name):
        """An object's name as a table (tex, materials, instances) knows it: as read, else without the package it is
        imported from (that package's own objects are read without it); None when neither is there."""
        if name in table: return name
        if name.count('.') < 2: return None
        top, rest = name.split('.', 1)
        entry = table.get(rest)
        path = (entry['at'] if isinstance(entry, dict) else entry)[0] if entry else ''
        return rest if path and os.path.splitext(os.path.basename(path))[0].lower() == top.lower() else None
    def texture_key(self, name): return self.key(self.tex, name) or name
    def place(self, table, name):
        """(package, export) of a material or an instance by a name read in another package; None when not read."""
        key = self.key(table, name)
        return (self.package(table[key][0]), table[key][1]) if key else None
    def package(self, path):
        pk = self.open.pop(path, None) or Package(path)
        self.open[path] = pk
        while len(self.open) > 3: self.open.popitem(last=False)
        return pk
    def scalar_value(self, m, p): return p.get('DefaultValue', 0.0) if p.get('ParameterName') not in m.scalar_values else m.scalar_values[p['ParameterName']]
    def vector_value(self, m, p):
        name = p.get('ParameterName')
        if name in m.vector_values: return m.vector_values[name]
        return p.get('DefaultValue', (0.0, 0.0, 0.0, 0.0))

def read_textures(pk, world):
    for i, e in enumerate(pk.exports):
        cls = pk.class_of(e)
        if cls in ('Texture2D', 'TextureCube', 'TextureRenderTarget2D', 'TextureMovie', 'TextureFlipBook', 'ScriptedTexture', 'TextureRenderTargetCube'):
            name = pk.full_name(i + 1)
            if name in world.tex: continue
            try: q = props(pk, e)
            except Exception: q = {}
            world.tex[name] = dict(cube='Cube' in cls, cls=cls, comp=str(q.get('CompressionSettings', 'TC_Default')),
                                   group=str(q.get('LODGroup', 'TEXTUREGROUP_World')), unpack=q.get('UnpackMin', 0.0),
                                   fmt=str(q.get('Format', '')), noalpha=bool(q.get('CompressionNoAlpha')), srgb=bool(q.get('SRGB', True)),
                                   at=(pk.path, i + 1),
                                   faces=[pk.full_name(q[f]) for f in ('FacePosX', 'FaceNegX', 'FacePosY', 'FaceNegY', 'FacePosZ', 'FaceNegZ') if q.get(f)])

# ---------------------------------------------------------------------------------------------------------------
# What a texture holds (NoteSimpleTextureContent): its first stored level of at most 16x16, decoded

def _dxt_colours(b, four):
    c0, c1 = struct.unpack_from('<HH', b, 0)
    def rgb(c): return [((c >> 11) & 31) / 31.0, ((c >> 5) & 63) / 63.0, (c & 31) / 31.0]
    a, z = rgb(c0), rgb(c1)
    if c0 > c1 or four: return [a, z, [(2 * x + y) / 3.0 for x, y in zip(a, z)], [(x + 2 * y) / 3.0 for x, y in zip(a, z)]]
    return [a, z, [(x + y) / 2.0 for x, y in zip(a, z)], [0.0, 0.0, 0.0]]

def _dxt_alphas(fmt, a):
    """A DXT block's 16 alphas: DXT3's four bits a texel, DXT5's two ends and three-bit indices, DXT1 opaque."""
    if fmt == 'PF_DXT3': return [((a[t // 2] >> ((t & 1) * 4)) & 15) / 15.0 for t in range(16)]
    if fmt != 'PF_DXT5': return [1.0] * 16
    e0, e1 = a[0] / 255.0, a[1] / 255.0
    ends = [e0, e1] + [((7 - i) * e0 + i * e1) / 7.0 if a[0] > a[1] else ((5 - i) * e0 + i * e1) / 5.0 if i < 5 else (0.0 if i == 5 else 1.0) for i in range(1, 7)]
    bits = int.from_bytes(bytes(a[2:8]), 'little')
    return [ends[(bits >> (3 * t)) & 7] for t in range(16)]

def _texels(fmt, w, h, d):
    """(colours, alphas) of a level."""
    if fmt in ('PF_DXT1', 'PF_DXT3', 'PF_DXT5'):
        bb = 8 if fmt == 'PF_DXT1' else 16
        out = []; alphas = []
        for k in range(max(1, (w + 3) // 4) * max(1, (h + 3) // 4)):
            col = d[k * bb + bb - 8:k * bb + bb]
            if len(col) < 8: return None
            cs = _dxt_colours(col, fmt != 'PF_DXT1'); idx, = struct.unpack_from('<I', col, 4)
            out += [cs[(idx >> (2 * t)) & 3] for t in range(16)]
            alphas += _dxt_alphas(fmt, d[k * bb:k * bb + 8])
        return out, alphas
    if fmt == 'PF_A8R8G8B8': return [[d[4 * i + 2] / 255.0, d[4 * i + 1] / 255.0, d[4 * i] / 255.0] for i in range(w * h)], [d[4 * i + 3] / 255.0 for i in range(w * h)]
    if fmt == 'PF_G8': return [[d[i] / 255.0] * 3 for i in range(w * h)], [1.0] * (w * h)
    return None

def texture_content(world, name):
    """(mean [3], normal-like, alpha mean) of a 2D texture, as NoteSimpleTextureContent notes it; None when not seen."""
    info = world.texture(name)
    if not info or info.get('cube') or 'at' not in info: return None
    if 'content' in info: return info['content']
    info['content'] = None
    try:
        pk = world.package(info['at'][0]); e = pk.exports[info['at'][1] - 1]
        rd = _Reader(pk, pk.image, e['off']); rd.r.i(); rd.tagged(e['off'] + e['size']); r = rd.r
        def bulk():
            flags, count, size, off = r.u(), r.i(), r.i(), r.i()
            if (flags & 1) or size <= 0: return None
            raw = r.raw(size)
            if not (flags & 0x12): return raw
            rr = R(raw); rr.u(); block = rr.i(); rr.i(); usz = rr.i()
            sizes = [(rr.i(), rr.i()) for _ in range((usz + block - 1) // block)]; out = b''
            for cs, us in sizes:
                c = rr.raw(cs); out += zlib.decompress(c) if flags & 2 else lzo_decompress(c, us)
            return out
        bulk()                                   # SourceArt
        for _ in range(r.i()):
            data = bulk(); sx, sy = r.i(), r.i()
            if data and sx <= 16 and sy <= 16:
                got = _texels(info['fmt'], sx, sy, data)
                if not got: break
                px, alphas = got
                n = len(px)
                unit = sum(1 for c in px if abs(math.sqrt(sum((x * 2 - 1) ** 2 for x in c)) - 1.0) < 0.2)
                mean = [sum(c[k] for c in px) / n for k in range(3)]
                # (and its colour's mean as the material's arithmetic sees it: an sRGB texture's decoded)
                linear = [sum((c[k] ** 2.2 if info.get('srgb', True) else c[k]) for c in px) / n for k in range(3)]
                info['content'] = (mean, unit >= n * 9 // 10 and mean[2] > 0.75 and abs(mean[0] - 0.5) < 0.15 and abs(mean[1] - 0.5) < 0.15,
                                   sum(alphas) / n, linear)
                break
    except Exception:
        info['content'] = None
    return info['content']

def texture_mean(name):
    """TextureMean: a texture's mean colour as stored (a cube's: its faces'); None when not seen."""
    info = _WORLD.texture(name) if _WORLD else None
    if not info: return None
    seen = [c for c in (texture_content(_WORLD, f) for f in (info.get('faces') or [name])) if c and not c[1]]
    return [sum(c[0][k] for c in seen) / len(seen) for k in range(3)] if seen else None

def index(paths, world):
    """Reads every package once for its textures' settings and its materials' and instances' places, keeping no
    package."""
    for f in paths:
        try: pk = Package(f)
        except Exception as ex: print(f'# {f}: {ex}', file=sys.stderr); continue
        read_textures(pk, world)
        for i, e in enumerate(pk.exports):
            cls = pk.class_of(e)
            if cls == 'Material': world.materials.setdefault(pk.full_name(i + 1), (f, i + 1))
            elif cls in ('MaterialInstanceConstant', 'MaterialInstanceTimeVarying'): world.instances.setdefault(pk.full_name(i + 1), (f, i + 1))

def units(paths, world):
    """(label, Material) of every material and instance of the packages, one package at a time."""
    for f in paths:
        try: pk = world.package(f)
        except Exception: continue
        yield from material_units(pk, world)

def tail_static_set(pk, e):
    """The static switches and masks of an instance with its own permutation: the FStaticParameterSet its export ends with."""
    d = pk.image[e['off']:e['off'] + e['size']]
    for nm in range(0, 12):
        end = len(d) - 4 - 44 * nm
        if end < 0 or struct.unpack_from('<i', d, end)[0] != nm: continue
        for ns in range(0, 48):
            st = end - 4 - 32 * ns
            if st < 16: break
            if struct.unpack_from('<i', d, st)[0] != ns: continue
            ok = True; sw = {}
            for k in range(ns):
                ni, nn, val, ov = struct.unpack_from('<iiii', d, st + 4 + 32 * k)
                if not (0 <= ni < len(pk.names)) or val not in (0, 1) or ov not in (0, 1): ok = False; break
                sw[pk.names[ni] if nn == 0 else f'{pk.names[ni]}_{nn - 1}'] = bool(val)
            if not ok: continue
            mk = {}
            for k in range(nm):
                ni, nn, r_, g, b, a, ov = struct.unpack_from('<iiiiiii', d, end + 4 + 44 * k)
                if not (0 <= ni < len(pk.names)): ok = False; break
                mk[pk.names[ni]] = (bool(r_), bool(g), bool(b), bool(a))
            if ok: return sw, mk
    return None

# ---------------------------------------------------------------------------------------------------------------
# Texture classifiers: vetoes on what a texture may be shown as

def classify(m, t):
    """'normal', 'cube' or 'colour': by the texture's settings, by being sampled into Normal, by its content; a normal
    map's alpha channel is no normal (a mask kept beside it)."""
    if t is None: return None
    info = m.world.texture(t.texture) or {}
    if info.get('cube'): return 'cube'
    if t.channel == 3: return 'colour'
    if 'Normalmap' in info.get('comp', '') or info.get('group', '').endswith('NormalMap'): return 'normal'
    if t.key in m.normal_keys: return 'normal'
    if info.get('unpack', 0.0) == -1.0: return 'normal'
    content = texture_content(m.world, t.texture) if t.texture else None
    if content and content[1]: return 'normal'
    return 'colour'

def is_mask(m, t):
    """A texture the material reads only through single channels."""
    return t is not None and t.key in m.channel_keys and t.key not in m.rgb_keys

def collect_keys(m, t, normal=False):
    if t is None: return
    if t.tex is not None:
        (m.normal_keys if normal else (m.rgb_keys if t.tex.channel == RGB else m.channel_keys)).add(t.tex.key)
    if t.mask is not None and not normal: m.channel_keys.add(t.mask.key)
    if t.blend:
        collect_keys(m, t.blend[0], normal); collect_keys(m, t.blend[1], normal)
        f = t.blend[2][1]
        if f is not None and f.tex is not None and not normal: m.channel_keys.add(f.tex.key)

def veto(m, t):
    """A term without what may not be shown: a normal map's read becomes unknown, a mask's colour its red channel."""
    if t is None: return None
    t = t.copy()
    if t.blend:
        a, b, (kind, f) = t.blend
        t.blend = (veto(m, a), veto(m, b), (kind, veto(m, f) if f is not None else f))
    if t.tex is not None:
        k = classify(m, t.tex)
        if k == 'normal':
            t.dropped.append('veto normal ' + repr(t.tex)); t.tex = None; t.unknown = True; m.vetoes['normal'] += 1
        elif t.tex.channel == RGB and is_mask(m, t.tex):
            t.dropped.append('veto mask ' + repr(t.tex)); t.tex = t.tex.with_channel(0); m.vetoes['mask'] += 1
    if t.mask is not None and classify(m, t.mask) == 'normal': t.dropped.append('veto normal ' + repr(t.mask)); t.mask = None
    return t

# ---------------------------------------------------------------------------------------------------------------
# Blends: what the programs draw of them

def typical(t):
    """A blend factor's likely value: a constant's own, a vertex colour's 1, a texture's or the view's 0.5."""
    if t is None: return 0.5
    if t.flat and not t.live and (not t.viewdep or t.fresnel): return t.const[0]
    if t.vcol is not None and t.tex is None: return 1.0
    return 0.5

def pick_branch(t, role):
    a, b, (kind, f) = t.blend
    w = typical(f)
    if f is not None and f.tex is not None and f.tex.oneminus: w = 1.0 - w
    if abs(w - 0.5) < 0.01: pick = a if score(a, role) >= score(b, role) else b
    else: pick = b if w > 0.5 else a
    pick = pick.copy(); pick.dropped.append('blend by ' + repr(f)); pick.scene = pick.scene or t.scene
    # (a branch the view's direction picks shows where the view puts it)
    if f is not None: pick.viewdep = pick.viewdep or f.viewdep or f.fresnel
    return pick

def collapse(t, role):
    while t is not None and t.blend: t = pick_branch(t, role)
    return t

def drawable_factor(kind, f):
    if kind == 'uniform': return True
    if kind == 'texture': return f.tex is not None and f.blend is None and f.mask is None
    if kind == 'vertex': return True
    return False

def cube_face_mean(name, face):
    """CubeFaceMean: a cube's face's mean colour as stored (face as FacePosX..FaceNegZ); None when not seen."""
    info = _WORLD.texture(name) if _WORLD else None
    faces = (info or {}).get('faces') or []
    c = texture_content(_WORLD, faces[face]) if len(faces) > face else None
    return c[0] if c and not c[1] else None

def cube_at_mean(t):
    """A cube's term without a texture, as a blend's branch: the blend programs draw no reflection, so the cube's mean
    colour. Read by the reflection vector as the material computes it, in tangent space, it is its +Z face's: that
    vector leaves the surface along its normal, where the cube's +Z face lies."""
    if t is None or t.blend or t.tex is not None or t.cube is None: return t
    t = t.copy()
    face = cube_face_mean(t.cube.value, 4) if getattr(t.cube, 'reflection', False) else None
    mean = face or texture_mean(t.cube.value) or [0.5] * 3
    t.const = [c * x for c, x in zip(t.const[:3], mean)] + t.const[3:]
    t.dropped.append('x cube ' + repr(t.cube) + (" at its +Z face's mean" if face else ' at its mean')); t.cube = None
    return t

def simplify(t, role):
    """One blend of two plain terms by a factor the programs read; deeper blends and blends of alike terms take a branch."""
    if t is None or not t.blend: return t
    a, b, (kind, f) = t.blend
    a, b = collapse(a, role), collapse(b, role)
    s = t.copy(); s.blend = (a, b, (kind, f))
    if not drawable_factor(kind, f) or (a.tex is None and b.tex is None) or same_look(a, b): return pick_branch(s, role)
    s.blend = (mask_at_mean(cube_at_mean(a)), mask_at_mean(cube_at_mean(b)), (kind, f))
    return s

def mask_at_mean(t):
    """MaskAtMean: a blend's branch times a mask: the blend programs read none, so the mask at its mean in the
    branch's constants (a mask whose texture was not seen stays, left out by the programs)."""
    if t is None or t.blend or t.mask is None or not read_seen(t.mask): return t
    t = t.copy(); mean = read_mean(t.mask)
    t.const = [c * mean for c in t.const[:3]] + t.const[3:]
    t.dropped.append('x mask ' + repr(t.mask) + ' at its mean'); t.mask = None
    return t

def same_look(a, b):
    """Two plain terms that draw alike: the same reads, tints and flags (a blend of them is either)."""
    def read(x): return None if x is None else (x.key, x.channel, x.uv, x.oneminus, x.offset)
    def look(t): return (read(t.tex), read(t.mask), read(t.cube), t.const, t.live, t.vcol, t.scene, t.depthfade, t.fresnel,
                         t.geometry, t.viewdep, t.unknown, t.zero, t.scenepow, t.plusscene)
    return not a.blend and not b.blend and look(a) == look(b)

# ---------------------------------------------------------------------------------------------------------------
# The rule table: per slot, the first rule whose predicate holds fires

def has_colour_texture(t):
    if t is None: return False
    if t.blend: return has_colour_texture(t.blend[0]) or has_colour_texture(t.blend[1])
    return (t.tex is not None and t.tex.channel == RGB) or t.cube is not None

def reads_scene(t):
    if t is None: return False
    if t.scene: return True
    if t.blend: return reads_scene(t.blend[0]) or reads_scene(t.blend[1]) or reads_scene(t.blend[2][1])
    return False

class Outcome:
    def __init__(self):
        self.rules = {}; self.draw = True; self.counters = collections.Counter()

RULES = []
def rule(slot, name):
    def deco(f): RULES.append((slot, name, f)); return f
    return deco

def modulates(r):
    """An opaque or masked material whose colour is a colour of its own times the scene behind it (not the scene alone)."""
    t = r['colour']
    if not r['scene'] or r['blend'] not in ('BLEND_Opaque', 'BLEND_Masked') or t is None or t.zero or not t.scene or t.blend: return False
    return t.tex is not None or bool(t.live) or t.vcol is not None or any(abs(c - 1.0) > 1e-4 for c in t.const[:3])

@rule('material', 'scene-powered')
def _(m, r, o):
    if not modulates(r) or not r['colour'].scenepow: return False
    o.draw = False; return True                         # (the scene raised to a power: a factor read from the scene itself)

@rule('material', 'scene-modulate')
def _(m, r, o):
    if not modulates(r): return False
    o.modulate = True; return True                      # (its colour, multiplied into what is behind it)

@rule('material', 'scene-opaque')
def _(m, r, o):
    if not r['scene'] or r['blend'] not in ('BLEND_Opaque', 'BLEND_Masked') or modulates(r): return False
    o.draw = False; return True                         # (a post-process material)

def readable_opacity(t):
    return t is not None and not t.scene and (t.tex is not None or plain(t))

def own_colour(r):
    """What a scene reader shows of its own: a colour texture, an additive material's channel of a texture (its own
    light), or a colour a translucent material covers the scene with."""
    t = r['colour']
    if has_colour_texture(t): return True
    if r['blend'] == 'BLEND_Additive' and t is not None and not t.zero and t.tex is not None: return True
    return r['blend'] == 'BLEND_Translucent' and readable_opacity(r['opacity']) and t is not None and not t.zero \
        and (t.tex is not None or plain(t))

@rule('material', 'scene-only')
def _(m, r, o):
    if not r['scene'] or own_colour(r): return False
    o.draw = False; return True

@rule('material', 'scene+colour')
def _(m, r, o): return r['scene']

@rule('material', 'as-is')
def _(m, r, o): return True

@rule('colour', 'blend')
def _(m, r, o): return r['colour'] is not None and r['colour'].blend is not None

@rule('colour', 'cube-reflect')
def _(m, r, o): t = r['colour']; return t is not None and t.tex is None and t.cube is not None

@rule('colour', 'team-mask')
def _(m, r, o): t = r['colour']; return r.get('team') is not None and t is not None and t.blend is None and t.tex is not None and t.mask is None

@rule('colour', 'texture')
def _(m, r, o): t = r['colour']; return t is not None and t.tex is not None and t.tex.channel == RGB

@rule('colour', 'channel')
def _(m, r, o): t = r['colour']; return t is not None and t.tex is not None

def plain(t):
    """A colour with no texture: constants, live uniforms, the vertex colour."""
    return t is not None and t.tex is None and t.blend is None and t.cube is None and not t.unknown and not t.fresnel and not t.geometry

@rule('colour', 'tint-only')
def _(m, r, o): return plain(r['colour'])

@rule('colour', 'flat-fallback')
def _(m, r, o): return True

@rule('emissive', 'emissive-none')
def _(m, r, o): return r['emissive'] is None or r['emissive'].zero

def reveal_read(r):
    """RevealRead: a mask a live value moves and nothing else does (a reveal), its read."""
    a = r['opacity']
    if r['blend'] == 'BLEND_Masked' and a is not None and a.tex is not None and a.tex.shift['mover'] and not a.tex.shift['animated']: return a.tex
    return None

@rule('emissive', 'emissive-edge')
def _(m, r, o):
    # (an emissive read moved by the live value that moves a reveal: its edge, left out as at rest)
    t, a = r['emissive'], reveal_read(r)
    return a is not None and t.tex is not None and t.tex.shift['mover'] == a.shift['mover']

@rule('emissive', 'emissive-texture')
def _(m, r, o): t = r['emissive']; return t.tex is not None and t.tex.channel == RGB

@rule('emissive', 'emissive-channel')
def _(m, r, o): return r['emissive'].tex is not None

@rule('emissive', 'emissive-tint')
def _(m, r, o): return plain(r['emissive']) and r['emissive'].vcol is None

@rule('emissive', 'emissive-dropped')
def _(m, r, o): return True

@rule('opacity', 'opacity-water-sheet')
def _(m, r, o): t = r['colour']; return r['blend'] == 'BLEND_Translucent' and t is not None and t.tex is None and t.blend is None and t.cube is not None

@rule('opacity', 'opaque')
def _(m, r, o): return r['opacity'] is None and (not r['scene'] or r['blend'] != 'BLEND_Translucent')

@rule('opacity', 'opacity-revealed')
def _(m, r, o):
    # (a reveal whose offset the programs cannot follow: the mesh whole, as the reveal leaves it)
    a = reveal_read(r)
    return a is not None and not a.followed()

@rule('opacity', 'opacity-view-faded')
def _(m, r, o): t = r['opacity']; return t is not None and (t.viewdep or t.fresnel) and t.blend is None and not t.scene

@rule('opacity', 'opacity-channel')
def _(m, r, o): t = r['opacity']; return t is not None and t.tex is not None

@rule('opacity', 'opacity-tint')
def _(m, r, o): t = r['opacity']; return t is not None and t.flat and t.vcol is None and not t.unknown and not t.scene and not t.fresnel

@rule('opacity', 'opacity-vertex')
def _(m, r, o): t = r['opacity']; return t is not None and t.tex is None and t.vcol is not None

@rule('opacity', 'opacity-default')
def _(m, r, o): return True

def reduce_material(m):
    p = m.p
    unlit = p.get('LightingModel', 'MLM_Phong') == 'MLM_Unlit'
    blend = p.get('BlendMode', 'BLEND_Opaque')
    m.vetoes = collections.Counter()
    normal = m.reduce(p.get('Normal'), 'normal') if not unlit else None
    collect_keys(m, normal, normal=True)
    diffuse = m.reduce(p.get('DiffuseColor'), 'diffuse') if not unlit else None
    # (a lit material's emissive is a glow beside its colour: the textures it multiplies mask it)
    emissive = m.reduce(p.get('EmissiveColor'), 'emissive' if diffuse is None or diffuse.zero else 'glow')
    opacity = None
    if blend == 'BLEND_Masked': opacity = m.reduce(p.get('OpacityMask'), 'opacity')
    elif blend in ('BLEND_Translucent', 'BLEND_Additive'): opacity = m.reduce(p.get('Opacity'), 'opacity')   # (additive: the colour times it)
    if opacity is not None: opacity = select(opacity, 'R')
    distortion = m.reduce(p.get('Distortion'), 'distortion') if blend not in ('BLEND_Opaque', 'BLEND_Masked') else None
    for t in (diffuse, emissive, opacity): collect_keys(m, t)
    from_emissive = diffuse is None or diffuse.zero
    # (a lit material without a diffuse colour, its emissive at most a channel's glow: its specular term as the colour, a
    # mask at its mean, times the mean of a Phong lobe of its power over every light direction, 1 / (2 (power + 1)))
    specular_colour = False
    if from_emissive and not unlit:
        specular = m.reduce(p.get('SpecularColor'), 'diffuse')
        if specular_base(specular) and glow_only(emissive):
            k = 1.0 / (2.0 * (m.specular_power() + 1.0))
            mask = read_mean(specular.mask) if specular.mask is not None else 1.0
            diffuse = specular.copy()
            if specular.mask is not None: diffuse.mask = None; diffuse.dropped.append(f'mask {specular.mask!r} at its mean')
            diffuse.const = [c * mask * k for c in specular.const[:3]] + specular.const[3:]
            collect_keys(m, diffuse); from_emissive = False; specular_colour = True
    colour, emissive = (emissive, None) if from_emissive else (diffuse, emissive)
    scene = reads_scene(colour) or reads_scene(emissive) or reads_scene(opacity) or (distortion is not None and not distortion.zero)
    colour_role = 'emissive' if from_emissive else 'diffuse'
    drawn = veto(m, simplify(colour, colour_role))
    # (a colour that is one texture's term, and a team colour its reduction left out of a sum or a blend's term)
    team = None
    shown_emissive = veto(m, collapse(emissive, 'emissive')) if emissive is not None else None
    if drawn is not None and drawn.blend is None and drawn.tex is not None and drawn.mask is None:
        # (the specular as the colour: a team colour among the emissive's glows, beside the glow the emissive keeps)
        if specular_colour: team = m.find_team(p.get('EmissiveColor'), 'emissive', shown_emissive or zero_term())
        else: team = m.find_team(p.get('EmissiveColor') if from_emissive else p.get('DiffuseColor'), colour_role, drawn)
    return dict(unlit=unlit, blend=blend, scene=scene, raw_colour=colour, normal=normal, distortion=distortion,
                colour=drawn, team=team, specular_colour=specular_colour,
                emissive=shown_emissive,
                opacity=veto(m, collapse(opacity, 'opacity')) if opacity is not None else None)

def specular_base(t):
    """A specular colour that can stand for a missing diffuse one: a texture's term, nothing that follows the view."""
    return t is not None and not t.zero and t.tex is not None and t.blend is None and t.cube is None \
        and not (t.scene or t.geometry or t.fresnel or t.viewdep or t.unknown or t.depthfade)

def glow_only(t):
    """An emissive that colours no more than a texture's channel lays out: none, or one channel (R, G, B or A)."""
    return t is None or t.zero or (t.tex is not None and t.tex.channel < 4 and t.blend is None and t.cube is None)

def shown(t):
    """The textures a term shows as colour."""
    if t is None: return []
    if t.blend: return shown(t.blend[0]) + shown(t.blend[1])
    return [t.tex] if t.tex is not None else []

def decide(m):
    r = reduce_material(m)
    o = Outcome()
    for slot in ('material', 'colour', 'emissive', 'opacity'):
        if slot != 'material' and not o.draw: break
        for s, name, f in RULES:
            if s == slot and f(m, r, o): o.rules[slot] = name; break
    # the counters: what must never be drawn
    if o.draw:
        for t in shown(r['colour']) + shown(r['emissive']):
            if classify(m, t) == 'normal': o.counters['normal-as-colour'] += 1
            if t.channel == RGB and is_mask(m, t): o.counters['mask-as-rgb'] += 1
        if r['scene'] and not getattr(o, 'modulate', False) and (r['blend'] in ('BLEND_Opaque', 'BLEND_Masked') or (r['blend'] == 'BLEND_Translucent' and o.rules.get('opacity') == 'opaque')):
            o.counters['scene-opaque'] += 1
    o.vetoes = m.vetoes
    return r, o

# ---------------------------------------------------------------------------------------------------------------
# Look classes: what a material looks like as drawn (GetSimpleLookClass), and the mesh program's features

LOOK_TAGS = ('translucent', 'masked', 'tinted', 'vertex colour', 'blend', 'emissive', 'env map', 'alpha')

def look_class(blend, tags, drawn=True):
    """GetSimpleLookClass: the tags in their order, 'plain texture' without any, 'not drawn'."""
    if not drawn: return 'not drawn'
    tags = set(tags)
    if blend in ('BLEND_Translucent', 'BLEND_Additive', 'BLEND_Modulate'): tags.add('translucent')
    if blend == 'BLEND_Masked': tags.add('masked')
    return '+'.join(t for t in LOOK_TAGS if t in tags) or 'plain texture'

def tint_is_one(t, adds_light=False):
    """A tint that changes nothing; a term times a direction fades (ViewFadeOf) where it adds light."""
    if t is not None and adds_light and (t.viewdep or t.fresnel): return False
    return t is None or (all(abs(c - 1.0) < 1e-6 for c in t.const[:3]) and not t.live)

def program_features(m, r, o):
    """The mesh program's features (ResolveSimpleReads) and the look class the rules give."""
    if not o.draw: return set(), 'not drawn'
    f = set(); tags = set(); c = r['colour']; blend = r['blend']
    base = None; base_term = c; is_blend = False
    rule_c = o.rules.get('colour')
    # (a blend in the description, whatever a mesh program draws of it: the look class is the description's)
    described_blend = rule_c in ('blend', 'team-mask') or \
        (rule_c in ('texture', 'channel', 'tint-only', 'cube-reflect') and c.mask is not None and c.tex is not None)
    if rule_c == 'blend':
        a, b, (kind, fac) = c.blend
        if kind == 'vertex':
            # (a mesh program has no vertex factor: the term the factor mostly picks)
            base_term = b if typical(fac) > 0.5 else a
        elif (b.tex.uv[0] if b.tex is not None else 0) > 1 or (fac.tex.uv[0] if kind == 'texture' and fac.tex is not None else 0) > 1:
            base_term = a  # (a read on coordinates past the second: the first term)
        else:
            is_blend = True; base_term = a; f |= {'Blend'} | ({'BlendByTexture'} if kind == 'texture' else set())
            if b.tex is not None and (b.tex.channel != RGB or b.tex.oneminus or b.tex.offset): f.add('SecondSelect')
            if b.tex is not None and b.tex.uv[0] == 1: f.add('SecondOnUV1')
            if kind == 'texture' and fac.tex is not None and fac.tex.uv[0] == 1: f.add('FactorOnUV1')
        base = base_term.tex
    elif rule_c in ('texture', 'channel', 'tint-only', 'cube-reflect'):
        base = c.tex
        if c.mask is not None and c.tex is not None and c.mask.uv[0] <= 1:
            is_blend = True; f |= {'Blend', 'BlendByTexture'} | ({'FactorOnUV1'} if c.mask.uv[0] == 1 else set())
    elif rule_c == 'team-mask':
        # (the colour blended toward the team colour by the mask's channel; a white texel as the second term)
        base = c.tex; mask = r['team'][0].tex
        if mask.uv[0] <= 1:
            is_blend = True; f |= {'Blend', 'BlendByTexture'} | ({'FactorOnUV1'} if mask.uv[0] == 1 else set())
    if base is not None and (base.channel != RGB or base.oneminus or base.offset): f.add('BaseSelect')
    if base is not None and base.uv[1:3] != (1.0, 1.0): f.add('TexTransform')
    if not is_blend and (base is None or not tint_is_one(base_term, blend == 'BLEND_Additive')):
        f.add('UniformColor')
        if not described_blend: tags.add('tinted')
    if base is not None and not described_blend and (base.channel != RGB or base.oneminus or base.offset): tags.add('tinted')
    if described_blend: tags.add('blend')
    if rule_c == 'cube-reflect': tags.add('env map')
    # (the cube drawn in the reflection, but by a material that reads the scene behind it)
    if rule_c == 'cube-reflect' and not r['scene'] and blend != 'BLEND_Translucent' and getattr(c.cube, 'reflection', False): f.add('EnvironmentCube')
    terms = [c.blend[0], c.blend[1]] if (c is not None and c.blend) else [c]
    vcol = any(t is not None and t.vcol is not None for t in terms)
    rule_o = o.rules.get('opacity', 'opaque'); op = r['opacity']
    source = 'one' if rule_o == 'opaque' else ('texture' if rule_o == 'opacity-channel' or (rule_o == 'opacity-view-faded' and op.tex is not None) else 'constant')
    if rule_o == 'opacity-water-sheet': op = None
    # (the vertex colour's alpha stays, a water sheet's half included)
    if source != 'one' and rule_o != 'opacity-revealed' and r['opacity'] is not None and r['opacity'].vcol is not None: vcol = True
    if vcol: f.add('VertexColor'); tags.add('vertex colour')
    if source == 'texture':
        a = op.tex; plain = not a.oneminus and not a.offset and tint_is_one(op) and rule_o != 'opacity-view-faded'
        # (a read a live value moves, the programs following its offset: moved by it)
        shift = {'AlphaShift'} if a.followed() else set()
        if plain and not shift and base is not None and a.key == base.key and a.channel == 3 and a.uv[1:3] == base.uv[1:3] and a.uv[0] == base.uv[0]: pass
        elif a.uv[0] == 1 and a.uv[1:3] == (1.0, 1.0):
            # (on the second coordinates: the mask texture's read, a stream every mesh program here is taken to have)
            f |= {'AlphaFromMask', 'AlphaSecondUV'} | shift | (set() if plain and a.channel == 0 else {'AlphaSelect'}); tags.add('alpha')
        elif plain and a.channel == 0 and a.uv[1:3] == (1.0, 1.0) and not f & {'SecondOnUV1', 'FactorOnUV1'}: f |= {'AlphaFromMask'} | shift; tags.add('alpha')
        else: f |= {'AlphaSelect'} | shift; tags.add('alpha')
    elif source == 'constant': f.add('AlphaConstant'); tags.add('alpha')
    if blend == 'BLEND_Opaque': f -= {'AlphaFromMask', 'AlphaSelect', 'AlphaConstant', 'AlphaSecondUV', 'AlphaShift'}; tags.discard('alpha')
    if blend == 'BLEND_Additive' and source != 'one': f.add('AlphaPremultiply')
    rule_e = o.rules.get('emissive')
    if rule_e == 'emissive-texture': f.add('Emissive'); tags.add('emissive')
    # (a luminance is read as the texture's colour, each channel's tint scaled to the read's mean)
    elif rule_e == 'emissive-channel' and r['emissive'].tex.channel == LUM: f.add('Emissive'); tags.add('emissive')
    elif rule_e == 'emissive-channel': f |= {'Emissive', 'EmissiveConstant', 'EmissiveChannel'}; tags.add('emissive')
    elif rule_e == 'emissive-tint': f.add('EmissiveConstant'); tags.add('emissive')
    if rule_e in ('emissive-texture', 'emissive-channel') and r['emissive'].mask is not None: f.add('EmissiveMask')
    return f, look_class(blend, tags)

def packages(paths):
    files = []
    for p in paths:
        if os.path.isdir(p):
            for root, _, names in os.walk(p):
                files += [os.path.join(root, n) for n in names if n.lower().endswith(('.upk', '.ut3', '.u'))]
        else: files.append(p)
    return sorted(files)

def material_units(pk, world):
    """(label, Material) for every material, and for every instance with a permutation of its own."""
    units = []
    for i, e in enumerate(pk.exports):
        cls = pk.class_of(e)
        if cls == 'Material':
            m = Material(world, pk, i + 1); m.scalar_values = {}; m.vector_values = {}
            units.append((pk.full_name(i + 1), m))
    for i, e in enumerate(pk.exports):
        cls = pk.class_of(e)
        if cls != 'MaterialInstanceConstant': continue
        try: q = props(pk, e)
        except Exception: continue
        if not q.get('bHasStaticPermutationResource'): continue
        st = tail_static_set(pk, e)
        if st is None: continue
        parent = q.get('Parent', 0)
        base = find_base_material(pk, parent, world, 0)
        if base is None: continue
        bpk, bidx = base
        m = Material(world, bpk, bidx, st[0], st[1], instance_texture_values(pk, q, world))
        m.scalar_values = {d.get('ParameterName'): d.get('ParameterValue', 0.0) for d in q.get('ScalarParameterValues', [])}
        m.vector_values = {d.get('ParameterName'): d.get('ParameterValue') for d in q.get('VectorParameterValues', [])}
        units.append((pk.full_name(i + 1) + ' (instance)', m))
    return units

def instance_texture_values(pk, q, world):
    """The textures an instance has for its parameters: those it sets, else those the nearest instance it is made from
    sets (FSimpleReducer::ParameterTexture), in this package or another, as find_base_material follows the chain."""
    values = {}
    for _ in range(16):
        for d in q.get('TextureParameterValues', []):
            if d.get('ParameterValue'): values.setdefault(d.get('ParameterName'), pk.full_name(d.get('ParameterValue')))
        parent = q.get('Parent', 0)
        if parent < 0:
            place = world.place(world.instances, pk.full_name(parent))
            if not place: break
            pk, parent = place
        if not parent or pk.class_of(pk.exports[parent - 1]) == 'Material': break
        try: q = props(pk, pk.exports[parent - 1])
        except Exception: break
    return values

def find_base_material(pk, idx, world, depth):
    """The UMaterial an instance's parent chain ends at, through instances in this package or in others, among the
    packages read."""
    if not idx or depth > 8: return None
    if idx > 0:
        e = pk.exports[idx - 1]; cls = pk.class_of(e)
        if cls == 'Material': return (pk, idx)
        try: q = props(pk, e)
        except Exception: return None
        return find_base_material(pk, q.get('Parent', 0), world, depth + 1)
    place = world.place(world.materials, pk.full_name(idx))
    if place: return place
    place = world.place(world.instances, pk.full_name(idx))
    if not place: return None
    ipk, iidx = place
    try: q = props(ipk, ipk.exports[iidx - 1])
    except Exception: return None
    return find_base_material(ipk, q.get('Parent', 0), world, depth + 1)

def census(paths):
    # (after --with: packages whose textures and materials the others refer to, not counted themselves)
    counted = paths[:paths.index('--with')] if '--with' in paths else paths
    world = World(); files = packages(counted); extra = packages(paths[len(counted) + 1:]) if '--with' in paths else []
    index(files + extra, world)
    rules = collections.Counter(); counters = collections.Counter(); unreduced = collections.Counter(); vetoes = collections.Counter()
    looks = collections.Counter(); feats = collections.Counter()
    seen = set(); n = 0; lines = []
    for label, m in units(files, world):
        if label in seen: continue
        seen.add(label); n += 1
        try: r, o = decide(m)
        except Exception as ex: rules[('error', type(ex).__name__)] += 1; continue
        for slot, name in o.rules.items(): rules[(slot, name)] += 1
        counters.update(o.counters); vetoes.update(o.vetoes)
        for cls in m.unreduced: unreduced[cls] += 1
        try: nf, nc = program_features(m, r, o)
        except Exception as ex: nf, nc = set(), 'error'
        looks[nc] += 1
        for name in nf: feats[name] += 1
        lines.append(f"{label}: look {nc}; {' '.join(f'{k}={v}' for k, v in o.rules.items())}  colour={r['colour']!r}" +
                     (f"  team={r['team'][0].tex!r} x {r['team'][1]!r}" if o.rules.get('colour') == 'team-mask' else '') +
                     (f"  emissive={r['emissive']!r}" if r['emissive'] is not None else '') +
                     (f"  opacity={r['opacity']!r}" if r['opacity'] is not None else '') +
                     (f"  COUNTERS {dict(o.counters)}" if o.counters else ''))
    for l in sorted(lines): print(l)
    print(f"\n{n} materials and instances with permutations of their own, {len(files)} packages")
    for slot in ('material', 'colour', 'emissive', 'opacity', 'error'):
        print(f"{slot}: " + ', '.join(f"{name} {c}" for (s, name), c in sorted(rules.items(), key=lambda kv: -kv[1]) if s == slot))
    print('counters: ' + ', '.join(f"{k} {counters.get(k, 0)}" for k in ('normal-as-colour', 'mask-as-rgb', 'scene-opaque')))
    print('vetoes: ' + ', '.join(f"{k} {v}" for k, v in vetoes.items()))
    print('expression classes reduced to their dominant input, by materials: ' + ', '.join(f"{k} {v}" for k, v in unreduced.most_common()))
    print('features of the mesh programs, by materials: ' + ', '.join(f"{k} {v}" for k, v in feats.most_common()))
    print('look classes: ' + ', '.join(f"{k} {v}" for k, v in looks.most_common()))

def show(path, part):
    world = World(); index([path], world)
    for label, m in units([path], world):
        if part not in label: continue
        r, o = decide(m)
        print(f"== {label}  {r['blend']} {'unlit' if r['unlit'] else 'lit'}  rules {o.rules}" + (f"  COUNTERS {dict(o.counters)}" if o.counters else ''))
        for k in ('raw_colour', 'colour', 'emissive', 'opacity', 'normal', 'distortion'):
            if r.get(k) is not None: print(f"   {k}: {r[k]!r}" + (f"   dropped: {r[k].dropped}" if r[k].dropped else ''))
        if r.get('team') is not None: print(f"   team: {r['team'][0].tex!r} x {r['team'][1]!r}")
        nf, nc = program_features(m, r, o)
        print(f"   look: {nc}, mesh program features {sorted(nf)}")

if __name__ == '__main__':
    if len(sys.argv) >= 3 and sys.argv[1] == 'census': census(sys.argv[2:])
    elif len(sys.argv) >= 3 and sys.argv[1] == 'show': show(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else '')
    else: sys.exit(__doc__)
