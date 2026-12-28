"""measure_cost.py - effort of the arm A runs from their agent transcripts (metrics_v1: C1-C4).

usage: python -I measure_cost.py            -> results/cost_A.json and a table
Per transcript (run<N>/transcript_base.jsonl, transcript_cr1.jsonl):
  tokens  = input + cache read + cache write + output, summed over every result record (a run that a
            background-task notice re-invoked has several); components kept apart
  turns   = num_turns summed over the result records (agent turns; arm A has no human messages)
  active  = sum of gaps between consecutive timestamped records, a gap > 15 min counted as 0 (metrics_v1 C1)
  wall    = last timestamp - first timestamp
"""
import datetime, glob, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
GAP_S = 15 * 60

def stamp(e):
    t = e.get('timestamp') or e.get('written_at')
    if not t:
        return None
    return datetime.datetime.fromisoformat(t.replace('Z', '+00:00')).timestamp()

def active_seconds(times):
    times = sorted(times)
    return sum(b - a for a, b in zip(times, times[1:]) if b - a <= GAP_S)

def measure(path):
    res, times = [], []
    for line in open(path, encoding='utf-8'):
        try:
            e = json.loads(line)
        except ValueError:
            continue
        t = stamp(e)
        if t is not None:
            times.append(t)
        if e.get('type') == 'result':
            res.append(e)
    u = {'input': 0, 'cache_read': 0, 'cache_write': 0, 'output': 0, 'thinking': 0}
    for r in res:
        us = r.get('usage', {})
        u['input'] += us.get('input_tokens', 0)
        u['cache_read'] += us.get('cache_read_input_tokens', 0)
        u['cache_write'] += us.get('cache_creation_input_tokens', 0)
        u['output'] += us.get('output_tokens', 0)
        u['thinking'] += us.get('output_tokens_details', {}).get('thinking_tokens', 0)
    return {'results': len(res), 'turns': sum(r.get('num_turns', 0) for r in res),
            'tokens': u['input'] + u['cache_read'] + u['cache_write'] + u['output'], 'components': u,
            'cost_usd_list': round(sum(r.get('total_cost_usd', 0) for r in res), 2),
            'active_min': round(active_seconds(times) / 60, 1), 'wall_min': round((max(times) - min(times)) / 60, 1),
            'agent_ms': sum(r.get('duration_ms', 0) for r in res),
            'model': sorted({m for r in res for m in r.get('modelUsage', {})}),
            'start': datetime.datetime.utcfromtimestamp(min(times)).isoformat() + 'Z'}

def main():
    out = {}
    for d in sorted(glob.glob(os.path.join(CMP, 'llm_only', 'run*'))):
        n = re.search(r'run(\d+)$', d).group(1)
        for k in ('base', 'cr1'):
            p = os.path.join(d, 'transcript_%s.jsonl' % k)
            if os.path.exists(p):
                out['A%s_%s' % (n, k)] = measure(p)
    json.dump(out, open(os.path.join(CMP, 'results', 'cost_A.json'), 'w'), indent=1)
    print('%-9s %8s %6s %11s %10s %9s %8s' % ('run', 'results', 'turns', 'tokens', 'output', 'active', 'wall'))
    for k, v in out.items():
        print('%-9s %8d %6d %11d %10d %7.1f m %6.1f m' % (k, v['results'], v['turns'], v['tokens'], v['components']['output'],
                                                        v['active_min'], v['wall_min']))

if __name__ == '__main__':
    main()
