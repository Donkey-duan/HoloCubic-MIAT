"""Render GHDL waveforms (VCD) of the accelerator as figures for the report.
usage: python plot_wave.py <wave.vcd> <out_dir>
"""
import sys, os
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt

vcd, out = sys.argv[1], sys.argv[2]
os.makedirs(out, exist_ok=True)

# ---- parse VCD
ids, scope, sig = {}, [], {}
with open(vcd) as f:
    lines = f.read().split('\n')
t = 0
in_header = True
for ln in lines:
    ln = ln.strip()
    if not ln:
        continue
    if in_header:
        p = ln.split()
        if p[0] == '$scope':
            scope.append(p[2])
        elif p[0] == '$upscope':
            scope.pop()
        elif p[0] == '$var':
            name = '.'.join(scope[1:] + [p[4].split('[')[0]])
            ids.setdefault(p[3], []).append(name)
            sig[name] = []
        elif p[0] == '$enddefinitions':
            in_header = False
        continue
    if ln[0] == '#':
        t = int(ln[1:])
        continue
    if ln[0] in '01xzUXZ-':
        val, i = ln[0], ln[1:]
    elif ln[0] == 'b':
        val, i = ln[1:].split()
    else:
        continue
    for name in ids.get(i, []):
        sig[name].append((t, val))

def value_at(name, tt):
    v = None
    for (ts, x) in sig[name]:
        if ts > tt:
            break
        v = x
    return v

def as_int(v):
    try:
        return int(v, 2)
    except (TypeError, ValueError):
        return None

clk_edges = [ts for ts, v in sig['clk'] if v == '1']
start_rise = [ts for ts, v in sig['start'] if v == '1']
finish_rise = [ts for ts, v in sig['finish'] if v == '1']

INK, MUTED, GRID = '#1f2430', '#6b7280', '#e5e7eb'
ACCENT = ['#2563eb', '#d97706', '#059669']

def draw(rows, t0, t1, fn, title):
    fig_h = 0.42 * len(rows) + 1.0
    fig, ax = plt.subplots(figsize=(12, fig_h), dpi=150)
    ns = 1e-6  # VCD time unit is fs in GHDL -> convert to ns below
    for k, (label, name, kind, color) in enumerate(rows):
        y = len(rows) - 1 - k
        ch = [(ts, v) for ts, v in sig[name]]
        pts = []
        cur = value_at(name, t0)
        pts.append((t0, cur))
        for ts, v in ch:
            if t0 < ts < t1:
                pts.append((ts, v))
        pts.append((t1, None))
        ax.text(-0.01, y + 0.3, label, transform=ax.get_yaxis_transform(), ha='right', va='center',
                fontsize=8, color=INK, family='monospace')
        if kind == 'bit':
            xs, ys = [], []
            for (a, va), (b, _) in zip(pts[:-1], pts[1:]):
                lv = 0.6 if va == '1' else 0.0
                xs += [a, b]
                ys += [y + lv, y + lv]
            ax.plot([x * ns for x in xs], ys, color=color, lw=1.2, solid_joinstyle='miter')
        else:
            for (a, va), (b, _) in zip(pts[:-1], pts[1:]):
                ax.fill_between([a * ns, b * ns], y + 0.05, y + 0.55, color=color, alpha=0.12, lw=0)
                ax.plot([a * ns, a * ns], [y + 0.05, y + 0.55], color=color, lw=0.8)
                iv = as_int(va)
                if iv is not None and (b - a) * ns > (t1 - t0) * ns / 70:
                    ax.text((a + b) / 2 * ns, y + 0.3, str(iv), ha='center', va='center', fontsize=6.5, color=INK)
    ax.set_xlim(t0 * ns, t1 * ns)
    ax.set_ylim(-0.4, len(rows))
    ax.set_yticks([])
    for s in ('left', 'right', 'top'):
        ax.spines[s].set_visible(False)
    ax.spines['bottom'].set_color(MUTED)
    ax.tick_params(axis='x', colors=MUTED, labelsize=7)
    ax.set_xlabel('time (ns), clock 100 MHz', fontsize=8, color=MUTED)
    ax.set_title(title, fontsize=10, color=INK, loc='left')
    ax.grid(axis='x', color=GRID, lw=0.5)
    fig.tight_layout()
    fig.savefig(os.path.join(out, fn))
    plt.close(fig)
    print('wrote', fn)

TOP = [('START', 'start', 'bit', ACCENT[0]), ('FINISH', 'finish', 'bit', ACCENT[0]),
       ('X530', 'dut.x530', 'bit', INK), ('X531', 'dut.x531', 'bit', INK), ('X532', 'dut.x532', 'bit', INK),
       ('X533', 'dut.x533', 'bit', INK), ('X534', 'dut.x534', 'bit', INK), ('b', 'dut.b', 'int', ACCENT[1]),
       ('X5310', 'dut.u_idct.x5310', 'bit', ACCENT[2]), ('X5311', 'dut.u_idct.x5311', 'bit', ACCENT[2]),
       ('X5312', 'dut.u_idct.x5312', 'bit', ACCENT[2]), ('X5313', 'dut.u_idct.x5313', 'bit', ACCENT[2]),
       ('X5314', 'dut.u_idct.x5314', 'bit', ACCENT[2]),
       ('X5330', 'dut.u_color.x5330', 'bit', ACCENT[1]), ('X5331', 'dut.u_color.x5331', 'bit', ACCENT[1]),
       ('X5332', 'dut.u_color.x5332', 'bit', ACCENT[1])]

# figure 1: whole MCU with 6 IDCT blocks (first MCU)
s0, f0 = start_rise[0], finish_rise[0]
draw(TOP, s0 - 30_000_000, f0 + 60_000_000, 'wave_mcu_idct.png',
     'G53 / G531 / G533 state registers - one MCU, 6 IDCT blocks (376 clocks)')
# figure 2: MCU with 6 DC blocks (third MCU)
s2, f2 = start_rise[2], finish_rise[2]
draw(TOP, s2 - 30_000_000, f2 + 60_000_000, 'wave_mcu_dc.png',
     'G53 / G531 / G533 state registers - one MCU, 6 DC-only blocks (286 clocks)')
# figure 3: zoom on the first IDCT block
IDCT = [('START', 'start', 'bit', ACCENT[0]), ('X531', 'dut.x531', 'bit', INK), ('X532', 'dut.x532', 'bit', INK),
        ('b', 'dut.b', 'int', ACCENT[1]),
        ('X5310', 'dut.u_idct.x5310', 'bit', ACCENT[2]), ('X5311', 'dut.u_idct.x5311', 'bit', ACCENT[2]),
        ('ci', 'dut.u_idct.ci', 'int', ACCENT[2]), ('X5312', 'dut.u_idct.x5312', 'bit', ACCENT[2]),
        ('ri', 'dut.u_idct.ri', 'int', ACCENT[2]), ('X5313', 'dut.u_idct.x5313', 'bit', ACCENT[2])]
draw(IDCT, s0 - 20_000_000, s0 + 420_000_000, 'wave_idct_zoom.png',
     'G531 IDCT engine - column pass (X5311, ci) and row pass (X5312, ri), blocks 0-1')
# figure 4: start of the colour pipeline
c_on = [ts for ts, v in sig['dut.u_color.x5331'] if v == '1'][0]
COL = [('X533', 'dut.x533', 'bit', INK), ('X5330', 'dut.u_color.x5330', 'bit', ACCENT[1]),
       ('X5331', 'dut.u_color.x5331', 'bit', ACCENT[1]), ('p (S1 issue)', 'dut.u_color.p', 'int', ACCENT[1]),
       ('v1', 'dut.u_color.v1', 'bit', ACCENT[0]), ('a1', 'dut.u_color.a1', 'int', ACCENT[0]),
       ('v2', 'dut.u_color.v2', 'bit', ACCENT[2]), ('a2 (S3 write)', 'dut.u_color.a2', 'int', ACCENT[2])]
draw(COL, c_on - 30_000_000, c_on + 120_000_000, 'wave_color_pipe.png',
     'G533 colour pipeline - S1 fetch / S2 multiply / S3 clip-pack-write, one pixel per clock')
