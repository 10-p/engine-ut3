#!/usr/bin/env python3
# compare.py <script> [step seconds] [from] [to]: the two records of a physics test (run.sh px, run.sh ref) side by
# side, by time: where the tagged actor A is, how it is turned, how fast it goes, and how far apart the two are.
import sys, math, bisect
name=sys.argv[1]; step=float(sys.argv[2]) if len(sys.argv)>2 else 0.5
t0=float(sys.argv[3]) if len(sys.argv)>3 else 0.0; t1=float(sys.argv[4]) if len(sys.argv)>4 else 1e9
def load(side):
    B=[];M=None
    for l in open(f'/home/ion/WorkUT3/.cache/px/{name}-{side}.log',errors='replace'):
        t=l.split()
        if not t: continue
        if t[0]=='B' and t[3]=='A': B.append((float(t[2]),[float(x) for x in t[4:]]))
        elif t[0]=='M': M=t[2:]
    return B,M
def at(B,t):
    ts=[b[0] for b in B]; i=bisect.bisect_left(ts,t)
    if i<=0: return B[0][1]
    if i>=len(B): return B[-1][1]
    (ta,a),(tb,b)=B[i-1],B[i]; f=(t-ta)/(tb-ta) if tb>ta else 0
    out=[]
    for k,(x,y) in enumerate(zip(a,b)):
        if k in (3,4,5):   # angles: the shorter way round
            d=((y-x+32768)%65536)-32768; out.append(x+d*f)
        else: out.append(x+(y-x)*f)
    return out
rb,rm=load('ref'); pb,pm=load('px')
print('mass ref',' '.join(rm[:4]) if rm else None,'| px',' '.join(pm[:4]) if pm else None)
print(' time |  ref: x y z  pitch yaw roll  speed | px: x y z  pitch yaw roll  speed | apart')
t=max(t0,max(rb[0][0],pb[0][0])); end=min(t1,rb[-1][0],pb[-1][0]); worst=0
while t<=end:
    r=at(rb,t); p=at(pb,t)
    sr=math.sqrt(r[6]**2+r[7]**2+r[8]**2); sp=math.sqrt(p[6]**2+p[7]**2+p[8]**2); d=math.dist(r[:3],p[:3]); worst=max(worst,d)
    w=lambda a:((a+32768)%65536)-32768
    print(f'{t:5.2f} | {r[0]:7.0f} {r[1]:7.0f} {r[2]:5.0f} {w(r[3]):6.0f} {w(r[4]):6.0f} {w(r[5]):6.0f} {sr:6.0f} | {p[0]:7.0f} {p[1]:7.0f} {p[2]:5.0f} {w(p[3]):6.0f} {w(p[4]):6.0f} {w(p[5]):6.0f} {sp:6.0f} | {d:5.0f}')
    t+=step
print('furthest apart: %.0f'%worst)
