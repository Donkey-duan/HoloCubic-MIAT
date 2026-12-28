"""estimate_b_base.py - arm B's base-system effort (metrics_v1 C4: "B low/high bounds, s from midpoint"),
estimated from the timestamps of the Claude Code session that built it.

usage: python -I estimate_b_base.py <session.jsonl> [start_utc] [end_utc]
       defaults: start 2026-12-14T06:31Z (the user's message turning the session from research to the project),
                 end 2026-12-14T14:40Z (modification time of the submitted code and report, 22:39 local)
writes results/cost_B_base.json (no message text: the session holds personal data).

Method:
  1. Main-chain records of the session (subagents run inside the main chain's waits) between start and end.
  2. Segments: from one human message to the next. Active time of a segment = sum of gaps between consecutive
     records, a gap > 15 min counted as 0 (the rule of C1, applied to both arms).
  3. Each tool call of the main chain is put in one class by the text of its input:
       gift      gift extension (bot, emoji, BLE upload, Wi-Fi, secrets, ordering the cube); board names and
                 "upload" are not gift words (the base system is flashed and tested on boards too)
       research  literature and novelty research (web search, research notes, the separate paper)
       report    the written report (.docx)
       base      the base system (core, jpeg, vhdl, hal, tests, tools, models, upstream source)
       other     anything else (chat, unclassified commands)
  4. low  = sum over segments of active * base / calls              (only work shown to be base)
     high = sum over segments of active * (base+report+other) / calls (all but gift and research; a segment
            without tool calls counts fully)
     A's base time includes writing its report, so the high bound includes B's report work.
"""
import datetime, json, os, re, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
GAP_S = 15 * 60

CLASSES = [
    ('gift', re.compile(r'gift|telegram|\bbot\b|bot_|emoji|\bqr\b|qr_|wifi|secrets\.h|imu_svc|meteor|prism|'
                        r'aliexpress|shopee|k10_factory|\bble\b|ble_|bluetooth', re.I)),
    ('research', re.compile(r'research_notes|reports/|icce|paper|literature|scholar|arxiv|ieee', re.I)),
    ('report', re.compile(r'\.docx|officecli|期末專題報告', re.I)),
    ('base', re.compile(r'work/(core|jpeg|vhdl|hal|tests|tools|data|docs|fw|build)|upstream/|grafcet|datapath|pixpipe|'
                        r'tjpgd|ghdl|idef0|sim_hw|hal_pc|hal_esp32|platformio|holocubic', re.I)),
]

def ts(e):
    t = e.get('timestamp')
    return datetime.datetime.fromisoformat(t.replace('Z', '+00:00')).timestamp() if t else None

def utc(s):
    return datetime.datetime.fromisoformat(s.replace('Z', '+00:00')).timestamp()

def is_human(e):
    if e.get('type') != 'user' or e.get('isMeta') or e.get('toolUseResult') is not None:
        return False
    c = e.get('message', {}).get('content')
    if isinstance(c, list):
        if any(isinstance(x, dict) and x.get('type') == 'tool_result' for x in c):
            return False
        c = ' '.join(x.get('text', '') for x in c if isinstance(x, dict) and x.get('type') == 'text')
    return isinstance(c, str) and bool(c.strip()) and not c.lstrip().startswith(
        ('<system-reminder>', '<task-notification>', '<local-command', '<command-name>', 'Caveat:'))

def classify(name, inp):
    if name in ('WebSearch', 'WebFetch'):
        return 'research'
    s = json.dumps(inp, ensure_ascii=False).replace('\\\\', '/')
    for k, rx in CLASSES:
        if rx.search(s):
            return k
    return 'other'

def main(src, start, end):
    recs = []
    for line in open(src, encoding='utf-8', errors='replace'):
        try:
            e = json.loads(line)
        except ValueError:
            continue
        t = ts(e)
        if t is None or e.get('isSidechain') or not (start <= t <= end):
            continue
        calls = []
        if e.get('type') == 'assistant':
            for c in e.get('message', {}).get('content', []) or []:
                if isinstance(c, dict) and c.get('type') == 'tool_use':
                    calls.append(classify(c.get('name'), c.get('input')))
        recs.append((t, is_human(e), calls))
    recs.sort(key=lambda r: r[0])
    segs = []
    for i, (t, h, calls) in enumerate(recs):
        if h or not segs:
            segs.append({'start': datetime.datetime.utcfromtimestamp(t).strftime('%m-%dT%H:%MZ'), 'active_s': 0.0,
                         'calls': {k: 0 for k in ('base', 'report', 'gift', 'research', 'other')}})
        for c in calls:
            segs[-1]['calls'][c] += 1
        if i + 1 < len(recs) and recs[i + 1][0] - t <= GAP_S:
            segs[-1]['active_s'] += recs[i + 1][0] - t
    low = high = 0.0
    for s in segs:
        n = sum(s['calls'].values())
        c = s['calls']
        s['low_s'] = s['active_s'] * c['base'] / n if n else 0.0
        s['high_s'] = s['active_s'] * (c['base'] + c['report'] + c['other']) / n if n else s['active_s']
        low += s['low_s']
        high += s['high_s']
    total = sum(s['active_s'] for s in segs)
    out = {'session': os.path.basename(src), 'window_utc': [datetime.datetime.utcfromtimestamp(start).isoformat() + 'Z',
                                                         datetime.datetime.utcfromtimestamp(end).isoformat() + 'Z'],
           'active_total_h': round(total / 3600, 2), 'low_h': round(low / 3600, 2), 'high_h': round(high / 3600, 2),
           'mid_h': round((low + high) / 7200, 2), 'human_messages': sum(1 for r in recs if r[1]),
           'calls': {k: sum(s['calls'][k] for s in segs) for k in ('base', 'report', 'gift', 'research', 'other')},
           'segments': [{k: (round(v / 60, 1) if k.endswith('_s') else v) for k, v in s.items()} for s in segs]}
    json.dump(out, open(os.path.join(CMP, 'results', 'cost_B_base.json'), 'w'), indent=1)
    for s in out['segments']:
        print('%s active %5.1f m  low %5.1f  high %5.1f  %s' % (s['start'], s['active_s'], s['low_s'], s['high_s'], s['calls']))
    print('window %s .. %s: active %.2f h, B base low %.2f h, high %.2f h, mid %.2f h; human messages %d; calls %s' % (
        out['window_utc'][0][:16], out['window_utc'][1][:16], out['active_total_h'], out['low_h'], out['high_h'],
        out['mid_h'], out['human_messages'], out['calls']))

if __name__ == '__main__':
    a = sys.argv[1:]
    main(a[0], utc(a[1] if len(a) > 1 else '2026-12-14T06:31:00Z'), utc(a[2] if len(a) > 2 else '2026-12-14T14:40:00Z'))
