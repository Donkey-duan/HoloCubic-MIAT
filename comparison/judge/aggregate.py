"""aggregate.py - D1 (judge score) and D3 (traceability) from the three judges (metrics_v1.md).

D1: per judge Σ w·level / 100 (1-5); s = (score - 1)/4; mean of judges.
D3: per requirement, both "design" and "evidence" by majority vote; s = count / 10.
Meaningful (RQ2, 1 vs 1): all three judges prefer the same report in both orders AND the D1
difference >= 0.10; per criterion, >= 1 level with all judges agreeing.

usage: python -I judge/aggregate.py   (from cmp/) -> results/judges.json
"""
import json
import os
import sys

sys.stdout.reconfigure(encoding='utf-8')
W = {'K1': 15, 'K2': 20, 'K3': 15, 'K4': 20, 'K5': 10, 'K6': 10, 'K7': 10}
JUDGES = ('J1', 'J2', 'J3')
mapping = json.load(open('results/xy_mapping.json', encoding='utf-8'))      # {"X": "A1"|"B", "Y": ...}
arm = {xy: mapping[xy] for xy in ('X', 'Y')}
raw = {j: json.load(open(f'judge/out/judge_{j}.json', encoding='utf-8')) for j in JUDGES}

per_arm = {}
for xy in ('X', 'Y'):
    totals = {j: sum(W[k] * raw[j]['scores'][xy][k]['level'] for k in W) / 100 for j in JUDGES}
    levels = {k: [raw[j]['scores'][xy][k]['level'] for j in JUDGES] for k in W}
    d3 = {}
    for r in [f'R{i}' for i in range(1, 11)]:
        votes = [raw[j]['traceability'][xy][r]['design'] and raw[j]['traceability'][xy][r]['evidence'] for j in JUDGES]
        d3[r] = sum(votes) >= 2
    mean = sum(totals.values()) / 3
    per_arm[arm[xy]] = {'text': xy, 'judge_totals': totals, 'levels': levels,
                        'judge_score_mean': round(mean, 4), 'D1_s': round((mean - 1) / 4, 4),
                        'D3_requirements': d3, 'D3_s': sum(d3.values()) / 10,
                        'judge_spread': round(max(totals.values()) - min(totals.values()), 4)}

prefs = {j: {'XY': arm[raw[j]['preference_XY']['prefer']], 'YX': arm[raw[j]['preference_YX']['prefer']],
             'read_order': [arm[x] for x in raw[j]['read_order']]} for j in JUDGES}
all_pref = {p for j in JUDGES for p in (prefs[j]['XY'], prefs[j]['YX'])}
unanimous = all_pref.pop() if len(all_pref) == 1 else None
d1_diff = per_arm['B']['D1_s'] - per_arm['A1']['D1_s']
criteria = {}
for k in W:
    b, a = per_arm['B']['levels'][k], per_arm['A1']['levels'][k]
    diffs = [bb - aa for bb, aa in zip(b, a)]
    if all(d >= 1 for d in diffs):
        criteria[k] = 'B higher, all judges'
    elif all(d <= -1 for d in diffs):
        criteria[k] = 'A1 higher, all judges'
    else:
        criteria[k] = 'no detectable difference'
out = {
    'mapping': mapping,
    'arms': per_arm,
    'preferences': prefs,
    'unanimous_preference': unanimous,
    'D1_difference_B_minus_A1': round(d1_diff, 4),
    'D1_meaningful': bool(unanimous) and abs(d1_diff) >= 0.10,
    'criteria': criteria,
    'raw': raw,
}
json.dump(out, open('results/judges.json', 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
for a in ('B', 'A1'):
    p = per_arm[a]
    print(a, 'totals', p['judge_totals'], 'D1_s', p['D1_s'], 'D3_s', p['D3_s'], 'spread', p['judge_spread'])
print('preferences', prefs)
print('unanimous', unanimous, '| D1 diff (B-A1)', round(d1_diff, 4), '| meaningful', out['D1_meaningful'])
print('criteria', criteria)
print('D3 B', [r for r, v in per_arm['B']['D3_requirements'].items() if not v], 'missing;',
      'A1', [r for r, v in per_arm['A1']['D3_requirements'].items() if not v], 'missing')
