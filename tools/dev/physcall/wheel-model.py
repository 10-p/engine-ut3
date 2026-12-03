#!/usr/bin/env python3
"""A body on wheels over the plane y=0 stepped as the layer steps it (PhysX 3.4's passes: gravity first, the passes with
bias, the positions moved with that velocity, the pass after), its rows the layer's: stops newest first, eNX27_SOFT
springs, clamped tires held to their patch (a place on the ground, let go past the skin width; 0.7 of the offset asked
back in the passes with bias, as libPhysXCore 2.7.3's row solver does: docs/porting/LOG.md, "The clamped tire holds
its patch"). Gives physcall/probes/wheel-clamped's 2.7.3 numbers within 3e-5 (most within 3e-7) on one wheel, two side
by side and two in a line (four at the corners it does not follow: 5e-3); cfg switches try other row orders ('order', 'postorder': a tuple of (kind, wheel)), bounds ('bound'),
a give in the clamped rows ('give') and no patch ('patch': False, the layer before).
  wheel-model.py <layout 0|1|2|3> <iterations> <damper> <value> [order]
  wheel-model.py check <wheel-clamped output on 2.7.3>: each line against the model, and the largest difference"""
import math, sys

def cross(a, b): return [a[1]*b[2]-a[2]*b[1], a[2]*b[0]-a[0]*b[2], a[0]*b[1]-a[1]*b[0]]
def dot(a, b): return a[0]*b[0]+a[1]*b[1]+a[2]*b[2]
def add(a, b, k=1.0): return [a[0]+b[0]*k, a[1]+b[1]*k, a[2]+b[2]*k]
def mv(M, v): return [dot(M[0], v), dot(M[1], v), dot(M[2], v)]
def mm(A, B): return [[sum(A[i][k]*B[k][j] for k in range(3)) for j in range(3)] for i in range(3)]
def tr(A): return [[A[j][i] for j in range(3)] for i in range(3)]
def norm(a):
    l = math.sqrt(dot(a, a)); return [x / l for x in a]
def rotv(axis_angle):
    # rotation matrix of a rotation vector
    th = math.sqrt(dot(axis_angle, axis_angle))
    if th < 1e-15: return [[1.0, 0, 0], [0, 1.0, 0], [0, 0, 1.0]]
    k = [x / th for x in axis_angle]; c = math.cos(th); s = math.sin(th); C = 1 - c
    x, y, z = k
    return [[c + x*x*C, x*y*C - z*s, x*z*C + y*s], [y*x*C + z*s, c + y*y*C, y*z*C - x*s], [z*x*C - y*s, z*y*C + x*s, c + z*z*C]]

def tirevalue(slip, es, ev, as_, av):
    slip = abs(slip)
    if slip < es:
        t = slip / es
        return ev * (t + t*t - t*t*t)
    if slip >= as_: return av
    t = (slip - es) / (as_ - es)
    return ev + (av - ev) * (3*t*t - 2*t*t*t)

class Body:
    def __init__(s, cfg):
        s.cfg = cfg; s.p = [0.0, cfg['y0'], 0.0]; s.R = rotv([0, 0, 0]); s.v = [0.0, 0.0, 0.0]; s.w = [0.0, 0.0, 0.0]
        s.loads = [0.0] * len(cfg['wheels'])
        s.since = [0] * len(cfg['wheels']); s.atstop = [False] * len(cfg['wheels']); s.n = 0
        s.place = [None] * len(cfg['wheels'])

    def step(s):
        cfg = s.cfg; h = 1.0 / 60.0; g = 9.81; m = cfg['mass']; I = cfg['inertia']
        skins = 0.05; radius = cfg['radius']; travel = cfg['travel']; k = cfg['spring']; c = cfg['damper']
        Iinv = mm(mm(s.R, [[1/I[0], 0, 0], [0, 1/I[1], 0], [0, 0, 1/I[2]]]), tr(s.R))
        up = mv(s.R, [0, 1.0, 0])
        rows = []
        for i, (wx, wz) in enumerate(cfg['wheels']):
            top = add(s.p, mv(s.R, [wx, 0.0, wz]))
            d = top[1] / up[1]
            if d > travel + radius or up[1] <= 0:
                rows.append(None); s.place[i] = None; continue
            P = add(top, up, -d); r = add(P, s.p, -1.0)
            n = [0.0, 1.0, 0.0]
            def mk(dirv, kind):
                a = cross(r, dirv); ia = mv(Iinv, a)
                K = 1.0/m + dot(a, ia)
                return dict(lin=dirv, ang=a, ia=ia, K=K, acc=0.0, wheel=i, kind=kind)
            load = s.loads[i]
            err = travel + radius - skins - max(d, radius)
            S = h*k + c
            sp = mk(n, 'spring'); sp.update(T=(0.7*(h*k/S)*err/h if S > 0 else 0.0), share=1.0 - 1.0/(1.0 + h*sp['K']*S), lo=0.0, hi=1e30)
            st = None
            if d < radius:
                st = mk(n, 'stop'); st.update(past=radius - skins - d, lo=0.0, hi=1e30)
            across = mv(s.R, [1.0, 0, 0])
            alongg = norm(cross(across, n)); acrossg = cross(n, alongg)
            vc = add(s.v, cross(s.w, r))
            sv = add(vc, [0.0, -g*h, 0.0])
            sa = dot(sv, acrossg); restv = add(sv, acrossg, -sa); rest = math.sqrt(dot(restv, restv))
            slip = 0.0 if (abs(sa) < 1e-5 and rest < 1e-5) else math.atan2(sa, rest)
            val = tirevalue(slip, *cfg['lat']) if (cfg.get('mask', 3) >> i & 1) else 0.0
            lim = val * load * max(dot(n, up), 0.0) * h * cfg.get("bscale", 1.0)
            gv = cfg.get('givev', 'slip')
            Vg = val if gv == 'slip' else cfg['lat'][1]
            grip = 6.5545e-8 * cfg.get('latstiff', 20000.0) * load * max(dot(n, up), 0.0) * Vg
            give = (h / grip) if (cfg.get('give') and grip > 0) else 0.0
            # the patch: its place where the wheel first stood, held while the ray's point is within the skin width of
            # it in the ground's plane, set again where the ray meets once it is further (and nothing asked back)
            off = [0.0, 0.0, 0.0]
            if cfg.get('patch', True):
                if s.place[i] is not None:
                    off = add(P, s.place[i], -1.0); off = add(off, n, -dot(off, n))
                    if dot(off, off) > 0.025 ** 2:
                        off = [0.0, 0.0, 0.0]; s.place[i] = list(P)
                else:
                    s.place[i] = list(P)
            ta = mk(acrossg, 'tire'); ta.update(T=-0.7 * dot(off, acrossg) / h, lo=-lim, hi=lim, give=give, rest0=rest, L=load * max(dot(n, up), 0.0) * h, r=r, ag=acrossg)
            # along: braked (locked), clamped by the long function at the slip speed
            sl = dot(sv, alongg)
            vl = tirevalue(sl, *cfg['lng'])
            liml = vl * load * max(dot(n, up), 0.0) * h
            gripl = 6.5545e-8 * cfg.get('lngstiff', 12000.0) * load * max(dot(n, up), 0.0) * vl
            givel = (h / gripl) if (cfg.get('give') and gripl > 0) else 0.0
            tl = mk(alongg, 'tire'); tl.update(T=-0.7 * dot(off, alongg) / h, lo=-liml, hi=liml, give=givel)
            rows.append(dict(stop=st, spring=sp, tire=ta, tirel=tl if liml > 0 else None))
        vel = [add(s.v, [0.0, -g, 0.0], h), list(s.w)]
        def rowvel(R): return dot(R['lin'], vel[0]) + dot(R['ang'], vel[1])
        def apply(R, d):
            vel[0] = add(vel[0], R['lin'], d/m); vel[1] = add(vel[1], R['ia'], d)
        def solve(R, post):
            if R is None: return
            vr = rowvel(R)
            if R['kind'] == 'spring':
                u = R['acc'] + R['share']/R['K'] * ((0.0 if post else R['T']) - vr)
            elif R['kind'] == 'stop':
                u = R['acc'] + (((min(0.0, 0.7*R['past']/h) if cfg.get('stoppost') else 0.0) if post else 0.7*R['past']/h) - vr)/R['K']
            else:
                u = R['acc'] + ((0.0 if post else R['T']) - vr)/(R['K'] + R.get('give', 0.0))
                bm = cfg.get('bound', 'fixed')
                if bm != 'fixed' and 'rest0' in R:
                    vc = add(vel[0], cross(vel[1], R['r']))
                    sa = dot(vc, R['ag'])
                    if bm == 'now':
                        rv = add(vc, R['ag'], -sa); rest = math.sqrt(dot(rv, rv))
                    elif bm == 'nowg':
                        rv = add(add(vc, R['ag'], -sa), [0.0, -9.81/60.0, 0.0]); rest = math.sqrt(dot(rv, rv))
                    else:
                        rest = R['rest0']
                    slip = 0.0 if (abs(sa) < 1e-5 and rest < 1e-5) else math.atan2(sa, rest)
                    lim = tirevalue(slip, *cfg['lat']) * R['L']
                    R['lo'], R['hi'] = -lim, lim
            u = min(R['hi'], max(R['lo'], u))
            dlt = u - R['acc']; R['acc'] = u; apply(R, dlt)
        order = cfg.get('order', 'layer')
        N = len(rows); rev = [i for i in range(N)[::-1] if rows[i] is not None]
        fwd = rev[::-1]
        s.n += 1
        for i in rev:
            if rows[i]['stop'] and not s.atstop[i]: s.since[i] = s.n
        srt = sorted(rev, key=lambda i: -s.since[i])
        s.atstop = [bool(R and R['stop']) for R in rows]
        def tires(i, post):
            solve(rows[i]['tire'], post); solve(rows[i]['tirel'], post)
        def one(post):
            order = cfg.get('postorder', cfg.get('order', 'layer')) if post else cfg.get('order', 'layer')
            if order == 'layer':
                for i in srt: solve(rows[i]['stop'], post)
                for i in rev: solve(rows[i]['spring'], post)
                for i in rev: tires(i, post)
            elif isinstance(order, tuple):
                for kd, i in order:
                    if rows[i] is None: continue
                    if kd == 'S': solve(rows[i]['stop'], post)
                    elif kd == 'K': solve(rows[i]['spring'], post)
                    elif kd == 'T': tires(i, post)
            elif isinstance(order, list):
                # a list of groups: (kinds, wheel order): each group goes over the wheels in its order, each wheel's rows of those kinds
                for kinds, wo in order:
                    idx = {'rev': rev, 'fwd': fwd, 'srt': srt}[wo]
                    for i in idx:
                        for kd in kinds:
                            if kd == 'S': solve(rows[i]['stop'], post)
                            elif kd == 'K': solve(rows[i]['spring'], post)
                            elif kd == 'T': tires(i, post)
            elif order == 'perwheel':
                for i in rev: solve(rows[i]['stop'], post); solve(rows[i]['spring'], post); tires(i, post)
            elif order == 'tiresfirst':
                for i in rev: tires(i, post)
                for i in rev: solve(rows[i]['stop'], post)
                for i in rev: solve(rows[i]['spring'], post)
            elif order == 'springtire':
                for i in rev: solve(rows[i]['stop'], post)
                for i in rev: solve(rows[i]['spring'], post); tires(i, post)
            elif order == 'fwd':
                for i in fwd: solve(rows[i]['stop'], post)
                for i in fwd: solve(rows[i]['spring'], post)
                for i in fwd: tires(i, post)
        for it in range(cfg['iters']): one(False)
        vm = [list(vel[0]), list(vel[1])]
        if cfg.get('post', True): one(True)
        s.p = add(s.p, vm[0], h)
        s.R = mm(rotv([x * h for x in vm[1]]), s.R)
        s.v, s.w = vel
        s.loads = [((R['spring']['acc'] + (R['stop']['acc'] if R['stop'] else 0.0)) / h) if R else 0.0 for R in rows]
        return rows

LAYOUTS = {0: [(-1.1, -1.5), (1.1, -1.5), (-1.1, 1.5), (1.1, 1.5)], 1: [(0.0, 0.0)], 2: [(-1.1, 0.0), (1.1, 0.0)], 3: [(0.0, -1.5), (0.0, 1.5)]}

def probe(layout, iters, damper, value, va, order='layer', settle=200, steps=1, bound='fixed', **kw):
    cfg = dict(mass=120.0, inertia=(160.0, 200.0, 60.0), radius=0.4, travel=0.3, spring=2000.0, damper=damper,
               wheels=LAYOUTS[layout], iters=iters, lat=(0.35, value, 1.4, value), lng=(0.1, 1.0, 2.0, 0.6), order=order, y0=0.75)
    cfg.update(kw)
    b = Body(cfg)
    so = cfg.get('settle_order')
    if so: cfg['order'] = so
    for i in range(settle): b.step()
    cfg['order'] = order; cfg['bound'] = bound
    y0 = b.p[1]; l0 = list(b.loads)
    b.v = [va, b.v[1], 0.0]
    out = []
    for i in range(steps):
        b.step(); out.append((list(b.v), list(b.w), list(b.loads), b.p[1]))
    return y0, l0, out

def check(path, **kw):
    import re
    worst = 0.0; cache = {}
    for line in open(path):
        m = re.search(r'(?:k(\S+) t(\S+) )?L(\d) i(\d+) c(\S+) f(\d+) va(\S+) vl\S+ V(\S+) y \S+ s(\d) v (\S+) (\S+) \S+ w \S+ \S+ (\S+) \|(.*)', line)
        if not m or m.group(6) != '64':
            continue
        k, t, L, it, c, f, va, V, st, vx, vy, wz, rest = m.groups()
        key = (int(L), int(it), float(c), float(V), float(va), float(k) if k else 2000.0, float(t) if t else 0.3)
        if key not in cache:
            cache[key] = probe(*key[:5], steps=3, spring=key[5], travel=key[6], **kw)[2]
        v, w, loads, y = cache[key][int(st) - 1]
        lib = (float(vx), float(vy), float(wz)); mod = (v[0], v[1], w[2])
        d = max(abs(a - b) for a, b in zip(lib, mod)); worst = max(worst, d)
        print('%s s%s | 2.7.3 %.7f %.7f %.7f | model %.7f %.7f %.7f | %.1e' % (' '.join(map(str, key)), st, *lib, *mod, d))
    print('largest difference %.2e' % worst)

if __name__ == '__main__':
    if sys.argv[1] == 'check':
        check(sys.argv[2]); sys.exit(0)
    L = int(sys.argv[1]); it = int(sys.argv[2]); c = float(sys.argv[3]); val = float(sys.argv[4]); order = sys.argv[5] if len(sys.argv) > 5 else 'layer'
    so = sys.argv[6] if len(sys.argv) > 6 else None
    y0, l0, out = probe(L, it, c, val, 0.01, order, settle_order=so)
    for v, w, loads, y in out:
        print('L%d i%d c%g V%g %s | y0 %.6f loads %s | v %.7f %.7f %.7f w %.7f %.7f %.7f | %s' % ((L, it, c, val, order, y0, ' '.join('%.3f' % l for l in l0)) + tuple(v) + tuple(w) + (' '.join('%.3f' % l for l in loads),)))
