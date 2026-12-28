"""measure_cost_b_cr.py - arm B's CR1 effort (metrics_v1 C1-C3), measured exactly from the session transcript.

usage: python -I measure_cost_b_cr.py <session.jsonl> <start_utc> <end_utc> [<excl_start> <excl_end> ...]
writes results/cost_B_cr1.json.
  window    from the CR start (B received the CR) to B declaring it done
  excluded  intervals of study-tool work inside the window (an oracle fix), removed from time, tokens, turns
  tokens    input + cache read + cache write + output of each assistant API response in the window, each
            response counted once (Claude Code writes one record per content block, all with the same
            message id and usage)
  turns     assistant API responses (the same unit as num_turns of arm A's result records)
  active    sum of gaps between consecutive main-chain records, a gap > 15 min counted as 0 (C1)
  human     human messages in the window (reported, metrics_v1 C3)
"""
import datetime, json, os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
GAP_S = 15 * 60

def utc(s):
    return datetime.datetime.fromisoformat(s.replace('Z', '+00:00')).timestamp()

def main(src, start, end, excl):
    def inside(t):
        return start <= t <= end and not any(a <= t <= b for a, b in excl)
    times, seen, human = [], {}, 0
    for line in open(src, encoding='utf-8', errors='replace'):
        try:
            e = json.loads(line)
        except ValueError:
            continue
        ts = e.get('timestamp')
        if not ts or e.get('isSidechain'):
            continue
        t = utc(ts)
        if not inside(t):
            continue
        times.append(t)
        if e.get('type') == 'assistant':
            m = e.get('message', {})
            if m.get('id') and m['id'] not in seen and m.get('usage'):
                seen[m['id']] = m['usage']
        elif e.get('type') == 'user' and e.get('toolUseResult') is None and not e.get('isMeta'):
            c = e.get('message', {}).get('content')
            if isinstance(c, str) and c.strip() and not c.lstrip().startswith('<'):
                human += 1
    times.sort()
    # the excluded intervals are cut out: a gap that spans one is not counted
    act = sum(b - a for a, b in zip(times, times[1:])
              if b - a <= GAP_S and not any(a < x0 and b > x1 - 1e-6 for x0, x1 in excl))
    u = {'input': 0, 'cache_read': 0, 'cache_write': 0, 'output': 0}
    for us in seen.values():
        u['input'] += us.get('input_tokens', 0)
        u['cache_read'] += us.get('cache_read_input_tokens', 0)
        u['cache_write'] += us.get('cache_creation_input_tokens', 0)
        u['output'] += us.get('output_tokens', 0)
    out = {'session': os.path.basename(src), 'window_utc': [sys.argv[2], sys.argv[3]],
           'excluded_utc': [[sys.argv[i], sys.argv[i + 1]] for i in range(4, len(sys.argv), 2)],
           'turns': len(seen), 'tokens': sum(u.values()), 'components': u, 'human_messages': human,
           'active_min': round(act / 60, 1), 'wall_min': round((end - start - sum(b - a for a, b in excl)) / 60, 1)}
    json.dump(out, open(os.path.join(CMP, 'results', 'cost_B_cr1.json'), 'w'), indent=1)
    print('B CR1: turns %d, tokens %d (input %d, cache read %d, cache write %d, output %d), active %.1f min, '
          'wall %.1f min, human messages %d' % (out['turns'], out['tokens'], u['input'], u['cache_read'],
                                                  u['cache_write'], u['output'], out['active_min'], out['wall_min'], human))

if __name__ == '__main__':
    a = sys.argv[1:]
    ex = [(utc(a[i]), utc(a[i + 1])) for i in range(3, len(a), 2)]
    main(a[0], utc(a[1]), utc(a[2]), ex)
