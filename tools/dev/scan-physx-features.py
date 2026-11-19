#!/usr/bin/env python3
# Which PhysX features the game's packages use: the names of force fields, cloth and fluids in each package's name table.
#   python3 -I tools/dev/scan-physx-features.py <folder of packages>...
import sys, os, glob, collections
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'tools'))
import upk
# names that mark content using PhysX features the layer leaves out: cloth, force fields, fluids
MARKS = ['RB_ForceFieldActor', 'NxForceField', 'ForceFieldShape', 'NxGenericForceField', 'NxForceFieldGeneric', 'NxForceFieldRadial',
         'NxForceFieldTornado', 'RB_CylindricalForceActor', 'ClothMesh', 'bEnableClothSimulation', 'ClothBones', 'ParticleModuleTypeDataPhysX',
         'ParticleModuleTypeDataMeshPhysX', 'PhysXParticleSystem', 'FluidEmitter', 'NxFluid', 'RB_RadialForceActor']
found = collections.defaultdict(list)
roots = sys.argv[1:]
n = 0
for root in roots:
    for p in glob.glob(os.path.join(root, '**', '*.u*'), recursive=True) + glob.glob(os.path.join(root, '**', '*.ut3'), recursive=True):
        try:
            pk = upk.Package(p)
        except Exception as e:
            continue
        n += 1
        names = set(getattr(pk, 'names', []) or [])
        for m in MARKS:
            if m in names:
                found[m].append(os.path.relpath(p, root))
print(n, 'packages read')
for m in MARKS:
    print('%-32s %4d  %s' % (m, len(found[m]), ' '.join(found[m][:6])))
