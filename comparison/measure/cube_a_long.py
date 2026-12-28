"""cube_a_long.py - one arm left alone on the cube for 190 s: how long each clip takes at each clock its idle rule picks.
usage: python3 measure/cube_a_long.py <port> <arm, built by cube_measure.py> <out.json>"""
import json, os, re, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__)); CMP = os.path.dirname(HERE); sys.path.insert(0, HERE)
port, arm, out = sys.argv[1:4]          # port '-' = only read the last log again
a = sys.argv; sys.argv = ['x', '--build']; import cube_measure as M; sys.argv = a
log = os.path.join(CMP, 'oracle', 'build', 'cube_' + arm, 'run_long.log')
if port != '-':
    d = M.setup(arm); rc, o = M.pio(d, '-t', 'upload', '--upload-port', port)
    if rc or o.count('Hash of data verified') != 4: sys.exit('upload failed\n' + o[-600:])
    subprocess.run([sys.executable, os.path.join(M.W, 'tools', 'cube_cmp_rec.py'), port, log, '190', ''], check=True)
L = open(log, encoding='utf-8', errors='replace').read()
# length of each clip under each clock, from the arm's own start / end lines; a clip during which the clock changed is left out
mhz, t0, clips = 240, None, {'dragon': {}, 'butterfly': {}}
for t, x in re.findall(r'\|\s+([0-9.]+) s  (video: .*)', L):
    k = re.search(r'CPU (\d+) MHz', x)
    if k: mhz, t0 = int(k.group(1)), None
    elif x.startswith('video: start'): t0 = float(t)
    elif ' end, ' in x and t0 is not None: clips['dragon' if 'dragon' in x else 'butterfly'].setdefault(str(mhz), []).append(round(float(t) - t0, 2)); t0 = None
res = {'arm': arm, 'clip_s': {'dragon': 9.95, 'butterfly': 2.3}, 'play_s': clips, 'clock_lines': re.findall(r'.*MHz.*', L)[:6]}
json.dump(res, open(out, 'w'), indent=1); print(res)
