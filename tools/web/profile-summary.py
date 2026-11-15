#!/usr/bin/env python3
"""Reads a trace written by page-boot.cjs's "profile" step (Chromium's sampling profiler on every thread) and
prints, for each thread that did work, where its time went: by function itself ("self") and by function with
everything it calls ("with callees").

    profile-summary.py <trace.json> [-n <rows>] [-t <substring of a function that names the thread wanted>]
                       [-g <regular expression>: only the "with callees" rows whose function matches, all of them]
                       [-f <function> <ms>: only the samples of the calls of <function> that took longer than <ms>
                        (WebFrame 50: the slow frames), with how many there were and how long]

Wasm functions carry the names of the module's name section; functions of the JavaScript glue (the WebGL calls
among them) are marked "js".
"""
import json, sys, collections

def main():
    args = sys.argv[1:]
    rows = 40
    want = None
    if '-n' in args:
        i = args.index('-n'); rows = int(args[i + 1]); del args[i:i + 2]
    grep = None
    if '-g' in args:
        import re
        i = args.index('-g'); grep = re.compile(args[i + 1]); del args[i:i + 2]
    frame_fn = None
    frame_ms = 0.0
    if '-f' in args:
        i = args.index('-f'); frame_fn = args[i + 1]; frame_ms = float(args[i + 2]); del args[i:i + 3]
    if '-t' in args:
        i = args.index('-t'); want = args[i + 1]; del args[i:i + 2]
    events = json.load(open(args[0]))
    names = {}
    profiles = {}
    for e in events:
        if e.get('name') == 'thread_name' and e.get('ph') == 'M':
            names[(e['pid'], e['tid'])] = e['args'].get('name', '')
    for e in events:
        if e.get('name') == 'Profile':
            profiles[e['id']] = {'thread': (e['pid'], e['tid']), 'nodes': {}, 'samples': [], 'deltas': []}
    for e in events:
        if e.get('name') != 'ProfileChunk' or e['id'] not in profiles:
            continue
        p = profiles[e['id']]
        data = e['args']['data']
        for n in data.get('cpuProfile', {}).get('nodes', []):
            cf = n['callFrame']
            url = cf.get('url', '')
            kind = 'wasm' if url.startswith('wasm://') or cf.get('codeType') == 'wasm' else ('js' if url else '')
            p['nodes'][n['id']] = (cf.get('functionName') or '(anonymous)', kind, n.get('parent'))
        p['samples'] += data.get('cpuProfile', {}).get('samples', [])
        p['deltas'] += data.get('timeDeltas', [])
    for pid, p in sorted(profiles.items(), key=lambda kv: -sum(kv[1]['deltas'])):
        nodes = p['nodes']
        self_t = collections.Counter()
        incl_t = collections.Counter()
        total = 0
        pairs = list(zip(p['samples'], p['deltas']))
        if frame_fn:
            # consecutive samples under the function are one call of it; keep the calls longer than asked
            def under(node):
                while node is not None and node in nodes:
                    if frame_fn in nodes[node][0]:
                        return True
                    node = nodes[node][2]
                return False
            calls, cur = [], []
            for node, dt in pairs:
                if dt >= 0 and node in nodes and under(node):
                    cur.append((node, dt))
                elif cur:
                    calls.append(cur); cur = []
            if cur:
                calls.append(cur)
            if not calls:
                continue
            lengths = sorted(sum(dt for _, dt in c) / 1000.0 for c in calls)
            slow = [c for c in calls if sum(dt for _, dt in c) / 1000.0 > frame_ms]
            print('--- %d calls of %s: median %.1f ms, 90%% %.1f ms, longest %.1f ms; %d longer than %g ms (%.1f ms in all)' % (
                len(calls), frame_fn, lengths[len(lengths) // 2], lengths[int(len(lengths) * 0.9)], lengths[-1], len(slow), frame_ms,
                sum(sum(dt for _, dt in c) for c in slow) / 1000.0))
            pairs = [x for c in slow for x in c]
        for node, dt in pairs:
            if dt < 0 or node not in nodes:
                continue
            total += dt
            name, kind, parent = nodes[node]
            self_t[(name, kind)] += dt
            seen = set()
            while node is not None and node in nodes:
                key = (nodes[node][0], nodes[node][1])
                if key not in seen:
                    seen.add(key)
                    incl_t[key] += dt
                node = nodes[node][2]
        idle = sum(v for (n, k), v in self_t.items() if n in ('(idle)',))
        busy = total - idle
        if busy < 0.02 * total or total == 0:
            continue
        if want and not any(want in n for (n, k) in incl_t):
            continue
        by_kind = collections.Counter()
        for (n, k), v in self_t.items():
            by_kind[k or n] += v
        print('=== thread %s "%s": %.1f s sampled, %.1f s busy (%.0f%%)' % (p['thread'], names.get(p['thread'], '?'), total / 1e6, busy / 1e6, 100.0 * busy / total))
        print('    by kind: ' + ', '.join('%s %.1f%%' % (k, 100.0 * v / busy) for k, v in by_kind.most_common(8) if k != '(idle)'))
        if grep:
            for (n, k), v in incl_t.most_common():
                if grep.search(n) and v >= 0.0005 * busy:
                    print('    %6.2f%%  (self %5.2f%%)  %-4s %s' % (100.0 * v / busy, 100.0 * self_t.get((n, k), 0) / busy, k, n[:150]))
            continue
        print('  self:')
        for (n, k), v in self_t.most_common(rows):
            if n == '(idle)':
                continue
            print('    %6.2f%%  %-4s %s' % (100.0 * v / busy, k, n[:150]))
        print('  with callees:')
        for (n, k), v in incl_t.most_common(rows):
            if n in ('(idle)', '(root)'):
                continue
            print('    %6.2f%%  %-4s %s' % (100.0 * v / busy, k, n[:150]))

if __name__ == '__main__':
    main()
