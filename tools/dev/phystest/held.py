#!/usr/bin/env python3
# held.py <record.log>...: the bodies a bone spring holds to their animated bones in a physics test's record (its A
# lines: deathanim.txt), one line per hold: how far off in units and degrees, at most and once it has settled (after
# 0.3 s). Fails when a settled hold is more than 65 degrees or 25 units off, or when no body was held. On PhysX 2.7.3
# the game's own characters are 26 degrees and 10 units off at most, RuneStorm's light skeleton 58 degrees. Which
# character the player has is drawn too, unless its profile names one.
import sys
SETTLED, DEGREES, UNITS = 0.3, 65.0, 25.0
bad = holds = 0
for name in sys.argv[1:]:
    held = {}
    for line in open(name, errors='replace'):
        t = line.split()
        if len(t) >= 7 and t[0] == 'A':
            runs = held.setdefault((t[3], t[4]), [[]])
            if runs[-1] and float(t[2]) - runs[-1][-1][0] > 0.5:
                runs.append([])
            runs[-1].append((float(t[2]), float(t[5]), float(t[6])))
    for (tag, bone), runs in held.items():
        for run in runs:
            late = [r for r in run if r[0] - run[0][0] >= SETTLED] or run[-1:]
            units, degrees = max(r[1] for r in late), max(r[2] for r in late)
            wrong = degrees > DEGREES or units > UNITS
            holds += 1
            bad += wrong
            print('%s: %s %s at %.2f, held %.2f s: at most %.1f units and %.0f degrees off, settled %.1f and %.0f%s' % (name, tag, bone, run[0][0],
                  run[-1][0] - run[0][0], max(r[1] for r in run), max(r[2] for r in run), units, degrees, '  TOO FAR' if wrong else ''))
print('%d holds, %d too far off' % (holds, bad) if holds else 'no body was held: run the script again (whether a death is animated is drawn)')
sys.exit(1 if bad or not holds else 0)
