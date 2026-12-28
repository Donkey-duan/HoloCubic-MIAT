"""make_xy.py - build the two anonymised texts the judges score (metrics_v1.md section 3).

B: chapters 1-5 of the MIAT report, read from the officecli ops that build it
   (work/build/report/ops.json); figures become Markdown images with their captions and
   absolute paths, so a judge can open them; tables become Markdown tables.
A1: sections 1-5 of llm_only/run1/REPORT.md without 5.8 (the change request: B's
   chapters 1-5 do not cover it) - the corresponding outline sections.
Removed from both: title page, names, dates, run/arm identifiers. Removed from B: §2.3 and
the AI-assistant row of the tools table (how the report was produced; the rubric says to
ignore authorship, and they would reveal the arm).

usage: python -I judge/make_xy.py <work_dir> <out_dir>
writes <out_dir>/X.md, <out_dir>/Y.md, and results/xy_mapping.json (not for judges)
"""
import json
import os
import re
import secrets
import sys

WORK, OUT = sys.argv[1], sys.argv[2]
CMP = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def parse_data(s):
    """officecli table data: "a","b";"c","d" -> [[a, b], [c, d]]"""
    rows, row, cell, i, q = [], [], '', 0, False
    while i < len(s):
        ch = s[i]
        if q:
            if ch == '"' and i + 1 < len(s) and s[i + 1] == '"':
                cell += '"'; i += 1
            elif ch == '"':
                q = False
            else:
                cell += ch
        elif ch == '"':
            q = True
        elif ch == ',':
            row.append(cell); cell = ''
        elif ch == ';':
            row.append(cell); rows.append(row); row, cell = [], ''
        else:
            cell += ch
        i += 1
    row.append(cell); rows.append(row)
    return rows


def md_table(rows):
    esc = lambda c: c.replace('|', '\\|').replace('\n', ' ').replace('\u000b', ' ')
    out = ['| ' + ' | '.join(esc(c) for c in rows[0]) + ' |', '|' + '---|' * len(rows[0])]
    out += ['| ' + ' | '.join(esc(c) for c in r) + ' |' for r in rows[1:]]
    return '\n'.join(out)


def b_markdown():
    ops = json.load(open(os.path.join(WORK, 'build', 'report', 'ops.json'), encoding='utf-8'))
    blocks, on, skip = [], False, False
    pending_pic = None
    for o in ops:
        if o.get('command') != 'add':
            continue
        t, p = o.get('type'), o.get('props', {})
        if t == 'paragraph':
            text, style = p.get('text', ''), p.get('style', '')
            if style == 'Heading1':
                on = bool(re.match(r'^[1-5]　', text))
                if not on and blocks:
                    if re.match(r'^[6-9]　', text):
                        break
            if not on:
                continue
            if style in ('Heading2', 'Heading3'):
                skip = text.startswith('2.3　')
            if skip:
                continue
            if style == 'Heading1':
                blocks.append('# ' + text)
            elif style == 'Heading2':
                blocks.append('## ' + text)
            elif style == 'Heading3':
                blocks.append('### ' + text)
            elif style == 'CodeBlock':
                blocks.append('```\n' + text.replace('\u000b', '\n') + '\n```')
            elif style == 'FigCaption' and pending_pic:
                blocks.append(f'![{text}]({pending_pic})')
                pending_pic = None
            elif style == 'FigCaption':
                blocks.append('**' + text + '**')
            elif text:
                blocks.append(text)
        elif t == 'picture' and on and not skip:
            pending_pic = p['src']
        elif t == 'table' and on and not skip:
            rows = parse_data(p['data'])
            rows = [r for r in rows if not r[0].startswith('Claude Code')]
            blocks.append(md_table(rows))
    return '\n\n'.join(blocks) + '\n'


def a1_markdown():
    text = open(os.path.join(CMP, 'llm_only', 'run1', 'REPORT.md'), encoding='utf-8').read()
    lines = text.split('\n')
    i0 = next(i for i, l in enumerate(lines) if l.startswith('## 1.'))
    i58 = next(i for i, l in enumerate(lines) if l.startswith('### 5.8'))
    i6 = next(i for i, l in enumerate(lines) if l.startswith('## 6.'))
    assert i0 < i58 < i6
    return '\n'.join(lines[i0:i58]).rstrip() + '\n'


b, a1 = b_markdown(), a1_markdown()
for name, body in (('B', b), ('A1', a1)):
    for bad in ('Claude', 'Anthropic', 'run1', 'llm_only', '本人與 AI'):
        if bad in body:
            print(f'warning: {name} contains {bad!r}')
os.makedirs(OUT, exist_ok=True)
x_is_b = secrets.randbelow(2) == 1
open(os.path.join(OUT, 'X.md'), 'w', encoding='utf-8', newline='\n').write(b if x_is_b else a1)
open(os.path.join(OUT, 'Y.md'), 'w', encoding='utf-8', newline='\n').write(a1 if x_is_b else b)
os.makedirs(os.path.join(CMP, 'results'), exist_ok=True)
json.dump({'X': 'B' if x_is_b else 'A1', 'Y': 'A1' if x_is_b else 'B'},
          open(os.path.join(CMP, 'results', 'xy_mapping.json'), 'w', encoding='utf-8'), indent=1)
print(f'X {len(open(os.path.join(OUT, "X.md"), encoding="utf-8").read())} chars, '
      f'Y {len(open(os.path.join(OUT, "Y.md"), encoding="utf-8").read())} chars; mapping in results/xy_mapping.json')
