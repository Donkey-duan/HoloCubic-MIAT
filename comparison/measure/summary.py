"""summary.py - every metrics_v1 parameter for B and A1-A3, normalised scores, composites,
A mean and range, and the "meaningful difference" rule (metrics_v1.md sections 1-2).

Reads results/*.json; a parameter whose measurement is missing is reported as pending and
the composites that need it are left out (never filled with a guess).

usage: python -I measure/summary.py   (from cmp/) -> results/summary.json, prints a table
"""
import json
import os
import sys

sys.stdout.reconfigure(encoding='utf-8')
R = 'results'
ARMS = ['B', 'A1', 'A2', 'A3']
A = ['A1', 'A2', 'A3']


def load(name):
    p = os.path.join(R, name)
    return json.load(open(p, encoding='utf-8')) if os.path.exists(p) else None


def oracle_rate(res, reqs):
    items = [c for c in res['checks'] if c['req'] in reqs and c.get('applicable', True) is not False]
    return sum(c['pass'] for c in items) / len(items) if items else None


def q7_of(k10):
    """(fps, Q7) from k10_measure.py's record: board.{boots, displays, fps_35_110s}; None = no board run yet"""
    if not k10:
        return None, None
    if k10.get('build') != 'ok':
        return None, 0.0
    b = k10.get('board')
    if not b or 'logger' in b:
        return None, None
    fps = b.get('fps_35_110s')
    if not (b.get('boots') and b.get('displays')):
        return fps, 0.0
    return fps, 0.5 + 0.5 * min((fps or 0) / 20, 1)

raw = {a: {} for a in ARMS}
for a in ARMS:
    base = load(f'{a}_base.json')
    cr = load(f'{a}_cr1.json')
    st = load('static_B.json' if a == 'B' else f'static_{a}_base.json')
    k10 = load('k10_B.json' if a == 'B' else f'k10_{a}_base.json')
    r = raw[a]
    r['Q1'] = oracle_rate(base, {'R1', 'R2', 'R3', 'R4', 'R6'})
    fr = base['frames']
    r['Q2'] = fr['match'] / fr['shown'] if fr['shown'] else 0.0
    r['Q3'] = oracle_rate(base, {'R7'})
    r['Q4'] = oracle_rate(base, {'R9'})
    r['Q5'] = oracle_rate(cr, {'CR1'})
    before = {c['id'] for c in base['checks'] if c['pass']}
    after = {c['id']: c['pass'] for c in cr['checks']}
    regressed = [i for i in before if not after.get(i, False)]
    r['Q6'] = 1 - len(regressed) / len(before)
    r['Q7_fps'], r['Q7'] = q7_of(k10)
    r['Q8'] = k10['q8']
    r['ram_static_kb'] = round(k10['sizes']['ram_static'] / 1024, 1)
    r['Q9_per_kloc'] = st['Q9']['per_kloc']
    r['Q10_share'] = st['Q10']['share']
    files = st['files']
    gen = [f for f in files if f.endswith('grafcet.c')] if a == 'B' else []
    tp = [f for f, v in files.items() if v.get('third_party_derived')]
    hand = {f: v for f, v in files.items() if f not in gen and f not in tp}
    fn = sum(v.get('functions', 0) for v in hand.values())
    r['Q10_share_handwritten'] = round(sum(v.get('ccn_gt15', 0) for v in hand.values()) / fn, 4) if fn else None
    r['loc_c'] = st['loc']['c']
    r['loc_vhdl'] = st['loc']['vhdl']
    r['flash_kb'] = round(k10['sizes']['flash'] / 1024, 1)

crd = load('cr_diff.json')
costA = load('cost_A.json')
cB, cBcr = load('cost_B_base.json'), load('cost_B_cr1.json')
for a in ARMS:
    raw[a]['Q11_lines'] = crd[a]['Q11_lines']
for a in A:
    raw[a]['C1_min'] = costA[f'{a}_cr1']['active_min']
    raw[a]['C2_tokens'] = costA[f'{a}_cr1']['tokens']
    raw[a]['C3_turns'] = costA[f'{a}_cr1']['turns']
    raw[a]['C4_h'] = round(costA[f'{a}_base']['active_min'] / 60, 3)
raw['B']['C1_min'] = cBcr['active_min']
raw['B']['C2_tokens'] = cBcr['tokens']
raw['B']['C3_turns'] = cBcr['turns']
raw['B']['C3_human_messages'] = cBcr['human_messages']
raw['B']['C4_h'] = cB['mid_h']
raw['B']['C4_h_bounds'] = [cB['low_h'], cB['high_h']]

jd = load('judges.json')
claims = load('claims_checked.json')
raw['B']['D1'] = jd['arms']['B']['D1_s']
raw['A1']['D1'] = jd['arms']['A1']['D1_s']
raw['B']['D3'] = jd['arms']['B']['D3_s']
raw['A1']['D3'] = jd['arms']['A1']['D3_s']
for a in ('B', 'A1'):
    raw[a]['D2'] = claims[a]['D2'] if claims else None


def lower_better(key, plus1=False):
    vals = {a: raw[a][key] for a in ARMS if raw[a].get(key) is not None}
    best = min(vals.values())
    return {a: ((1 + best) / (1 + v) if plus1 else best / v) for a, v in vals.items()}


s = {a: {} for a in ARMS}
for a in ARMS:
    for q in ('Q1', 'Q2', 'Q3', 'Q4', 'Q5', 'Q6', 'Q7', 'Q8'):
        s[a][q] = raw[a][q]
    s[a]['Q10'] = 1 - raw[a]['Q10_share']
for q, key, p1 in (('Q9', 'Q9_per_kloc', True), ('Q11', 'Q11_lines', True), ('C1', 'C1_min', False),
                   ('C2', 'C2_tokens', False), ('C3', 'C3_turns', False), ('C4', 'C4_h', False)):
    for a, v in lower_better(key, p1).items():
        s[a][q] = v
for a in ('B', 'A1'):
    for d in ('D1', 'D2', 'D3'):
        s[a][d] = raw[a][d]
# C4 rule: B has bounds; if the ranking flips between them, "undetermined", s = 1 for both arms
lo, hi = raw['B']['C4_h_bounds']
amin, amax = min(raw[a]['C4_h'] for a in A), max(raw[a]['C4_h'] for a in A)
c4_flip = (lo < amax) and (hi > amin)
if c4_flip:
    for a in ARMS:
        s[a]['C4'] = 1.0

W = {'RQ1': {'Q1': 18, 'Q2': 12, 'Q3': 14, 'Q4': 8, 'Q5': 10, 'Q6': 8, 'Q7': 10, 'Q8': 6, 'Q9': 5, 'Q10': 4, 'Q11': 5},
     'RQ2': {'D1': 60, 'D2': 25, 'D3': 15},
     'RQ3': {'C1': 35, 'C2': 30, 'C3': 15, 'C4': 20}}
comp = {a: {} for a in ARMS}
for a in ARMS:
    for rq, w in W.items():
        if any(s[a].get(k) is None for k in w):
            comp[a][rq] = None                          # pending or not applicable (RQ2: A1 only)
        else:
            comp[a][rq] = round(sum(w[k] * s[a][k] for k in w) / 100, 4)

THRESH_PCT = {'C1_min', 'C2_tokens', 'C3_turns', 'C4_h', 'ram_static_kb', 'Q9_per_kloc', 'Q11_lines'}


def verdict(key, score_like):
    """meaningful only if B lies outside the A range and |B - mean A| reaches the threshold"""
    b = raw['B'].get(key) if not score_like else s['B'].get(key)
    av = [(raw[a].get(key) if not score_like else s[a].get(key)) for a in A]
    if b is None or any(v is None for v in av):
        return {'B': b, 'A': av, 'verdict': 'pending'}
    mean = sum(av) / 3
    lo_, hi_ = min(av), max(av)
    th = 0.25 * mean if key in THRESH_PCT else 0.10
    outside = b < lo_ or b > hi_
    meaningful = outside and abs(b - mean) >= th and not (key == 'C4_h' and c4_flip)
    out = {'B': b, 'A_mean': round(mean, 4), 'A_range': [lo_, hi_], 'threshold': round(th, 4),
           'verdict': ('meaningful: B ' + ('higher' if b > mean else 'lower')) if meaningful else 'no detectable difference'}
    if hi_ - lo_ > th:
        out['A_unstable'] = True
    return out


verdicts = {}
for q in ('Q1', 'Q2', 'Q3', 'Q4', 'Q5', 'Q6', 'Q7', 'Q8', 'Q9', 'Q10', 'Q11'):
    verdicts[q] = verdict(q, True)
for key in ('ram_static_kb', 'Q10_share', 'Q11_lines', 'C1_min', 'C2_tokens', 'C3_turns', 'C4_h'):
    verdicts[key] = verdict(key, False)
for rq in ('RQ1', 'RQ3'):
    b = comp['B'][rq]
    av = [comp[a][rq] for a in A]
    if b is None or None in av:
        verdicts[rq] = {'verdict': 'pending'}
    else:
        mean = sum(av) / 3
        outside = b < min(av) or b > max(av)
        verdicts[rq] = {'B': b, 'A_mean': round(mean, 4), 'A_range': [min(av), max(av)],
                        'verdict': ('meaningful: B ' + ('higher' if b > mean else 'lower'))
                        if outside and abs(b - mean) >= 0.10 else 'no detectable difference'}
verdicts['RQ2'] = {'B': comp['B']['RQ2'], 'A1': comp['A1']['RQ2'],
                   'D1': {'unanimous_preference': jd['unanimous_preference'],
                          'difference_B_minus_A1': jd['D1_difference_B_minus_A1'],
                          'meaningful': jd['D1_meaningful']},
                   'criteria': jd['criteria']}
out = {'raw': raw, 'score': s, 'composite': comp, 'verdict': verdicts, 'C4_ranking_flips': c4_flip}
json.dump(out, open(os.path.join(R, 'summary.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

keys = ['Q1', 'Q2', 'Q3', 'Q4', 'Q5', 'Q6', 'Q7', 'Q8', 'Q9', 'Q10', 'Q11', 'D1', 'D2', 'D3', 'C1', 'C2', 'C3', 'C4']
fmt = lambda v: '—' if v is None else (f'{v:.3f}' if isinstance(v, float) else str(v))
print('param  ' + '  '.join(f'{a:>6}' for a in ARMS))
for k in keys:
    print(f'{k:<6} ' + '  '.join(f'{fmt(s[a].get(k)):>6}' for a in ARMS))
for rq in W:
    print(f'{rq:<6} ' + '  '.join(f'{fmt(comp[a][rq]):>6}' for a in ARMS))
for k, v in verdicts.items():
    if k != 'RQ2':
        print(k, v['verdict'], '(A unstable)' if v.get('A_unstable') else '')
print('RQ2', verdicts['RQ2'])
