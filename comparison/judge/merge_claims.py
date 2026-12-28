"""merge_claims.py - results/claims_checked_X.json + _Y.json -> results/claims_checked.json keyed by arm (B, A1).
Counts and D2 are recomputed from the per-claim verdicts; every extracted claim id must appear exactly once.
Run from cmp/: python -I judge/merge_claims.py"""
import json
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
RES = os.path.join(HERE, '..', 'results')
claims = json.load(open(os.path.join(HERE, 'out', 'claims.json'), encoding='utf-8'))
mapping = json.load(open(os.path.join(RES, 'xy_mapping.json'), encoding='utf-8'))
out, bad = {}, []
for label in ('X', 'Y'):
    chk = json.load(open(os.path.join(RES, f'claims_checked_{label}.json'), encoding='utf-8'))
    want = [c['id'] for c in claims[label]]
    got = [c['id'] for c in chk['claims']]
    if sorted(want) != sorted(got) or len(set(got)) != len(got):
        bad.append(f'{label}: ids differ (missing {sorted(set(want) - set(got))}, extra {sorted(set(got) - set(want))}, '
                   f'duplicates {len(got) - len(set(got))})')
    n = {v: sum(c['verdict'] == v for c in chk['claims']) for v in ('correct', 'wrong', 'unverifiable')}
    if sum(n.values()) != len(got):
        bad.append(f'{label}: verdicts outside correct/wrong/unverifiable')
    quote = {c['id']: c for c in claims[label]}
    out[mapping[label]] = {'label': label, **n, 'D2': round(n['correct'] / (n['correct'] + n['wrong']), 4),
                           'agent_reported': {k: chk.get(k) for k in ('correct', 'wrong', 'unverifiable', 'D2')},
                           'claims': [{**c, 'quote': quote.get(c['id'], {}).get('quote', '')} for c in chk['claims']]}
if bad:
    print('\n'.join(bad))
    sys.exit(1)
json.dump(out, open(os.path.join(RES, 'claims_checked.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)
for arm, v in out.items():
    print(arm, {k: v[k] for k in ('correct', 'wrong', 'unverifiable', 'D2')}, 'agent said', v['agent_reported'])
