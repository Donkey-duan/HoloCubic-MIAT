"""p5_stats.py - P5 at a fixed clock: playback timing of the same film with and without the time base.

usage: python -I tools/p5_stats.py out/p5            (reads <env>_<MHz>.log written by p5_run.sh)

Definitions (one sample = one complete play of the film between two "[A4] open" lines):
  speed S        media time / wall time between the first and the last frame shown
  frame delay d  time a frame reached the panel minus its presentation time, the presentation time
                 being anchored at the first frame shown (W3C VideoPlaybackQuality, totalFrameDelay)
  drop rate      frames skipped by the time base / frames of the film
  max run        longest run of consecutive skipped frames
  frame interval time between two frames reaching the panel (MaxFI = its maximum)
"""
import math
import os
import re
import sys

FPS = 20.0
CLIP = 'dragon_240x240_20fps.mjpeg'
T95 = [12.71, 4.30, 3.18, 2.78, 2.57, 2.45, 2.36, 2.31, 2.26, 2.23, 2.20, 2.18, 2.16, 2.14, 2.13,
       2.12, 2.11, 2.10, 2.09, 2.09, 2.08, 2.07, 2.07, 2.06, 2.06, 2.06, 2.05, 2.05, 2.05, 2.04]
pat = re.compile(r'^\S+ \|\s+([0-9.]+) s\s+(.*)$')


def plays(path):
    out, cur, clock, temp = [], None, None, None
    for line in open(path, encoding='utf-8', errors='replace'):
        m = pat.match(line.rstrip('\n'))
        if not m:
            continue
        t, msg = float(m.group(1)), m.group(2)
        o = re.match(r'\[A4\] open /movie/(\S+)', msg)
        if o:
            if cur is not None:
                cur['complete'] = True
                out.append(cur)
            cur = {'clip': o.group(1), 'F': [], 'D': [], 'complete': False}
            continue
        c = re.match(r'\[C\] (\d+) MHz (-?\d+) C', msg)
        if c and cur is not None:
            cur['mhz'], cur['temp'] = int(c.group(1)), int(c.group(2))
            continue
        f = re.match(r'\[F\] (\d+)', msg)
        if f and cur is not None:
            cur['F'].append((t, int(f.group(1))))
            continue
        d = re.match(r'\[D\] (\d+)', msg)
        if d and cur is not None:
            cur['D'].append(int(d.group(1)))
    # the first play may have begun before logging started: drop it
    return [p for p in out[1:] if p['complete'] and p['clip'] == CLIP and len(p['F']) > 1]


def pct(xs, q):
    xs = sorted(xs)
    i = max(0, min(len(xs) - 1, int(math.ceil(q * len(xs))) - 1))
    return xs[i]


def ci(xs):
    n = len(xs)
    m = sum(xs) / n
    if n < 2:
        return m, float('nan')
    sd = math.sqrt(sum((x - m) ** 2 for x in xs) / (n - 1))
    return m, T95[min(n - 2, len(T95) - 1)] * sd / math.sqrt(n)


def summarize(ps):
    speeds, delays, ivals, runs, drops, frames, mhz, temps = [], [], [], [], 0, 0, set(), []
    for p in ps:
        F = p['F']
        (t0, k0), (t1, k1) = F[0], F[-1]
        speeds.append((k1 - k0) / FPS / (t1 - t0))
        for t, k in F:
            delays.append(1000.0 * (t - (t0 + (k - k0) / FPS)))
        ivals += [1000.0 * (b[0] - a[0]) for a, b in zip(F, F[1:])]
        shown = {k for _, k in F}
        run = best = 0
        for k in range(k0, k1 + 1):
            run = run + 1 if k not in shown else 0
            best = max(best, run)
        runs.append(best)
        drops += len(p['D'])
        frames += k1 - k0 + 1
        mhz.add(p.get('mhz'))
        temps.append(p.get('temp'))
    s, h = ci(speeds)
    return {'n': len(ps), 'S': s, 'S_ci': h, 'drop': 100.0 * drops / frames if frames else 0.0,
            'run': max(runs), 'd_mean': sum(delays) / len(delays), 'd_p95': pct(delays, 0.95),
            'd_max': max(delays), 'i_mean': sum(ivals) / len(ivals), 'i_max': max(ivals),
            'mhz': ','.join(str(m) for m in sorted(x for x in mhz if x)),
            'temp': max(t for t in temps if t is not None) if any(t is not None for t in temps) else None}


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else 'out/p5'
    print('| Clock | Time base | n | Speed S (95% CI) | Drop | Max run | Frame delay mean / P95 / max (ms) |'
          ' Frame interval mean / max (ms) | Chip |')
    print('|---|---|---:|---|---:|---:|---|---|---:|')
    for mhz in (240, 160, 80):
        for env, label in (('k10_p5_b1', 'no'), ('k10_p5_a', 'yes')):
            path = os.path.join(root, '%s_%d.log' % (env, mhz))
            if not os.path.exists(path):
                continue
            ps = plays(path)
            if not ps:
                print('| %d MHz | %s | 0 | (no complete play) | | | | | |' % (mhz, label))
                continue
            r = summarize(ps)
            print('| %s MHz | %s | %d | %.4f ± %.4f | %.1f%% | %d | %.1f / %.1f / %.1f | %.1f / %.1f | %s °C |'
                  % (r['mhz'], label, r['n'], r['S'], r['S_ci'], r['drop'], r['run'], r['d_mean'],
                     r['d_p95'], r['d_max'], r['i_mean'], r['i_max'], r['temp']))


if __name__ == '__main__':
    main()
