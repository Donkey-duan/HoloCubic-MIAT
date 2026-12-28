"""cube_cmp_stats.py - the original's media app against ours, both on the gift cube (logs of cube_cmp.sh).

usage: python3 -I tools/cube_cmp_stats.py [out/cmp_cube]     -> tables on the screen, <dir>/summary.json
One sample = one complete play of a film between two "[A4] open" lines (p5_stats.py has the definitions:
speed S, frame delay, drop rate, frame interval). First play of a log is left out. up_free / ours_free are also cut
by the time since the start, because the original changes its clock at 90 s and 120 s without a touch.
"""
import importlib.util, json, math, os, re, sys
here = os.path.dirname(os.path.abspath(__file__))
spec = importlib.util.spec_from_file_location('p5_stats', os.path.join(here, 'p5_stats.py'))
P = importlib.util.module_from_spec(spec); spec.loader.exec_module(P)
FPS, FILMS = 20.0, {'dragon': 199, 'butterfly': 46}


def plays(path):
    out, cur = [], None
    for line in open(path, encoding='utf-8', errors='replace'):
        m = P.pat.match(line.rstrip('\n'))
        if not m: continue
        t, msg = float(m.group(1)), m.group(2)
        o = re.match(r'\[A4\] open /movie/(\w+?)_', msg)
        if o:
            if cur: cur['end'] = t; out.append(cur)
            cur = {'film': o.group(1), 't': t, 'F': [], 'D': [], 'dec': [], 'mhz': None, 'temp': None}
        elif cur is None: continue
        elif msg.startswith('[C]'):
            a = msg.split(); cur['mhz'], cur['temp'] = int(a[1]), int(a[3])
        elif msg.startswith('[F]'):
            a = msg.split(); cur['F'].append((t, int(a[1])))
            if len(a) > 2: cur['dec'].append(float(a[2]))
        elif msg.startswith('[D]'): cur['D'].append(int(msg.split()[1]))
    return out[1:]


def summ(ps):
    if not ps: return None
    S, iv, dl, drop, n, dec = [], [], [], 0, 0, []
    for p in ps:
        F = p['F']; (t0, k0), (t1, k1) = F[0], F[-1]
        S.append((k1 - k0) / FPS / (t1 - t0))
        dl += [1000 * (t - (t0 + (k - k0) / FPS)) for t, k in F]
        iv += [1000 * (b[0] - a[0]) for a, b in zip(F, F[1:])]
        drop += len(p['D']); n += len(F) + len(p['D']); dec += p['dec']
    m, h = P.ci(S)
    return {'plays': len(ps), 'S': round(m, 4), 'S_ci': None if math.isnan(h) else round(h, 4), 'fps_shown': round(1000 * len(iv) / sum(iv), 2),
            'drop_pct': round(100 * drop / n, 2), 'delay_ms': [round(x, 1) for x in (sum(dl) / len(dl), P.pct([abs(x) for x in dl], .95), max(dl, key=abs))],
            'interval_ms': [round(x, 1) for x in (sum(iv) / len(iv), P.pct(iv, .95), max(iv))], 'decode_ms': round(sum(dec) / len(dec), 2) if dec else None,
            'length_s': round(sum(p['F'][-1][0] - p['F'][0][0] for p in ps) / len(ps), 2), 'temp': [min(p['temp'] or 0 for p in ps), max(p['temp'] or 0 for p in ps)],
            'mhz': sorted({p['mhz'] for p in ps})}


def text(root, name):
    f = os.path.join(root, name + '.log')
    return open(f, encoding='utf-8', errors='replace').read() if os.path.exists(f) else ''


def r1(x): return round(x, 1)


def others(root, res):
    """memory, clock, temperature, photos, film change, visits: everything that is not one play of a film"""
    M = r'\|\s+([0-9.]+) s  \[M\] free internal (\d+) B, largest block (\d+) B,(?: sent (\d+) KB,)? (\d+) MHz (\d+) C'
    for who in ('up', 'ours'):
        s = text(root, who + '_240')
        if s:
            m = [[float(x) if x else 0 for x in y] for y in re.findall(M, s)]
            a = re.search(r'\[U\].*?free internal (\d+) B', s)
            if not m or not a: continue
            res['memory ' + who] = {'start_free': int(a.group(1)), 'playing_free': int(min(x[1] for x in m)), 'playing_block': int(min(x[2] for x in m))}
            if who == 'ours':
                n = len(re.findall(r'\[F\] ', s[:s.rindex('[M]')])); res['sent ours'] = {'KB_per_frame': r1(m[-1][3] / n), 'full_frame_KB': 112.5}
        s = text(root, who + '_free')
        if s:
            m = [[float(x) if x else 0 for x in y] for y in re.findall(M, s)]
            for a, b in ((60, 90), (150, 191)):
                x = [y for y in m if a <= y[0] <= b]
                if x: res['temp %s %d-%d s' % (who, a, b)] = {'C': r1(sum(y[5] for y in x) / len(x)), 'mhz': sorted({int(y[4]) for y in x})}
            res['clock ' + who] = [[float(a), int(b)] for a, b in re.findall(r'\|\s+([0-9.]+) s  \[A61\] cpu \d+ -> (\d+) MHz', s)]
        s = text(root, who + '_photo'); ph = {}
        for n, ms, bad in re.findall(r'\[P\] \S*?(photo\d)\.jpg ([0-9.]+) (\d)', s): assert bad == '0'; ph.setdefault(n, []).append(float(ms))
        if ph: res['photo ' + who] = dict({n: round(sum(v) / len(v), 2) for n, v in sorted(ph.items())}, mean=round(sum(map(sum, ph.values())) / sum(map(len, ph.values())), 2), n=sum(map(len, ph.values())))
        t0, lat = None, []
        for t, w in re.findall(r'\|\s+([0-9.]+) s  \[(T\] tilt|F\] 0 )', text(root, who + '_switch')):
            if w[0] == 'T': t0 = float(t)
            elif t0 is not None: lat.append(1000 * (float(t) - t0)); t0 = None
        if lat: res['switch ' + who] = {'n': len(lat), 'mean': r1(sum(lat) / len(lat)), 'min': r1(min(lat)), 'max': r1(max(lat))}
    for n in (253, 6):
        s = text(root, 'up_leak%d' % n); v = re.findall(r'visit (\d+): free (\d+) B', s)
        if v: f0 = int(re.search(r'start free (\d+)', s).group(1)); res['leak up %d' % n] = {'start': f0, 'visits': int(v[-1][0]), 'lost_per_visit': r1((f0 - int(v[-1][1])) / int(v[-1][0])), 'crash': 'Guru' in s or 'Rebooting' in s}
    s = text(root, 'ours_leak253'); m = re.search(r'10000 visits in ([0-9.]+) s, pictures not shown (\d+), free (\d+) -> (\d+) B \(change (-?\d+) B\)', s)
    if m:
        k = re.search(r'shows (\d+) different films of (\d+); longest search for the next one ([0-9.]+) ms', s)
        res['leak ours 253'] = {'visits': 10000, 'not_shown': int(m.group(2)), 'change': int(m.group(5)), 'films': int(k.group(1)), 'search_ms': float(k.group(3))}
    s = text(root, 'fastbench'); b = {}
    for f, a, o, h, p, q, r in re.findall(r'\[fast\] /\w+/(\w+?)(?:_\S+)?\.\w+: ms per picture at 240 MHz: TJpgDec ([0-9.]+), this ([0-9.]+) = header ([0-9.]+) \+ A52 ([0-9.]+) \+ A53 ([0-9.]+) \+ A54 ([0-9.]+)', s):
        b[f] = dict(zip(('tjpgdec', 'ours', 'header', 'A52', 'A53', 'A54'), map(float, (a, o, h, p, q, r))))
    if b: res['bench'] = b; res['bench random'] = dict(zip(('mcus', 'differ', 'vector', 'c'), map(int, re.search(r'random MCUs (\d+): (\d+) differ; cycles per MCU vector (\d+), C (\d+)', s).groups())))


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else 'out/cmp_cube'
    res = {}
    for name in ('up_240', 'up_160', 'up_80', 'up_free', 'ours_free', 'ours_240', 'ours_160', 'ours_80', 'ours_240u', 'ours_160u', 'ours_80u'):
        f = os.path.join(root, name + '.log')
        if not os.path.exists(f): continue
        ps = [p for p in plays(f) if len(p['F']) > 1]
        for film, frames in FILMS.items():
            q = [p for p in ps if p['film'] == film and len(p['F']) + len(p['D']) >= frames - 1]
            cuts = {'': (0, 1e9)}
            if name == 'up_free': cuts = {' <90 s': (0, 88), ' 90-120 s': (91.5, 118), ' >120 s': (121.5, 1e9)}
            if name == 'ours_free': cuts = {'': (0, 1e9), ' >120 s': (121.5, 1e9)}
            for c, (a, b) in cuts.items():
                s = summ([p for p in q if p['t'] >= a and p['end'] <= b])
                if s: res['%s %s%s' % (name, film, c)] = s
    for name in ('up_240', 'up_160', 'up_80', 'up_free', 'ours_240', 'ours_160', 'ours_80', 'ours_free'):
        x = [float(v) for v in re.findall(r'\[I\] ([0-9.]+)', text(root, name))][2:]
        if x: res['sensor ' + name] = {'n': len(x), 'mean': r1(sum(x) / len(x)), 'min': min(x), 'max': max(x)}
    for name in ('ours_240', 'ours_160', 'ours_80', 'ours_free'):                 # G7: the sensor task's own statistics, 5 s at a time
        x = [(int(n), float(a), float(b), float(c)) for n, a, b, c in re.findall(r'\[J\] sensor read (\d+) times, every ([0-9.]+) ms, shortest ([0-9.]+), longest ([0-9.]+)', text(root, name))][1:]
        if x: N = sum(y[0] for y in x); res['sense ' + name] = {'n': N, 'mean': round(sum(y[0] * y[1] for y in x) / N, 2), 'min': min(y[2] for y in x), 'max': max(y[3] for y in x)}
    others(root, res)
    for k, v in res.items(): print('%-28s %s' % (k, json.dumps(v)))
    json.dump(res, open(os.path.join(root, 'summary.json'), 'w'), indent=1)


main()
