#!/usr/bin/env python3
# The physics a level places, map by map: the exports of each map whose class is a rigid-body actor (KActor and its
# kin, which the level's props are), a constraint actor (RB_*JointActor, RB_HingeActor ...), a thruster, an impulse
# or force actor, or a mover that the physics sees (InterpActor). Sub-objects (body and constraint setups and
# instances, of the vehicles and pawns cooked into a map) are not counted. The maps with none are counted, not listed.
#   python3 -I tools/dev/scan-physics-actors.py <folder of maps>...
import sys, os, glob, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import upk
def physical(cls):
    if cls.endswith('Setup') or cls.endswith('Instance') or cls == 'RB_Handle':
        return False
    return 'KActor' in cls or 'KAsset' in cls or cls.startswith('RB_') or cls.endswith('InterpActor')
maps = sorted(set(p for root in sys.argv[1:] for p in glob.glob(os.path.join(root, '**', '*.ut3'), recursive=True)))
totals = collections.Counter(); empty = 0
for p in maps:
    try:
        pk = upk.Package(p)
    except Exception as e:
        print('%-28s unreadable: %s' % (os.path.basename(p), e)); continue
    count = collections.Counter(pk.class_of(e) for e in pk.exports if physical(pk.class_of(e)))
    if not count:
        empty += 1; continue
    totals.update(count)
    print('%-28s %s' % (os.path.basename(p)[:-4], ' '.join('%s %d' % kv for kv in sorted(count.items()))))
print('%d maps, %d with none of these' % (len(maps), empty))
print('all maps:', ' '.join('%s %d' % kv for kv in sorted(totals.items())))
