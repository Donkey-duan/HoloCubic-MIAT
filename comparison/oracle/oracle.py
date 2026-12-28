"""oracle.py - requirement-based tests of one arm on the neutral PC platform (metrics_v1: Q1-Q6).

usage: python -I oracle.py "<build command, {exe} = program to write>" <arm name> <out.json>
                           [--vhdl DIR] [--cr] [--sd DIR] [--sd-cr DIR] [--keep DIR]

Output:
  {"build": "ok|fail", "checks": [{"id": "O3.2", "req": "R3", "pass": true|false|"n/a", "detail": "..."}],
   "hang": <runs that hung>, "frames": {"shown": n, "match": m, "uniform": u}}

Every expected value comes from the requirements (arm_a/task_base.md, task_cr1.md), platform/README.md,
platform/cmp_config.h, ACCEL_SPEC.md and the data files (decoded by the reference TJpgDec, refdec.c);
nothing comes from either arm's code. Screens are recognised by their frame hash: a frame is a menu
card, a photo, a slide or a video frame when its hash equals the reference decode of that file.
"""
import argparse, glob, json, os, re, shutil, statistics, subprocess, sys

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
FP = os.path.dirname(CMP)
PLATFORM = os.path.join(CMP, 'platform')
TJPG = os.path.join(FP, 'upstream', 'HoloCubic_AIO', 'AIO_Firmware_PIO', 'lib', 'TJpg_Decoder', 'src')
GHDL = os.path.join(FP, 'tools', 'ghdl', 'bin', 'ghdl.exe')
SD = os.path.join(FP, 'work', 'data', 'sd')
SD_CR1 = os.path.join(FP, 'work', 'data', 'sd_cr1')
GOLDEN = os.path.join(FP, 'work', 'golden', 'pp_photos.txt')
sys.path.insert(0, HERE)
import scen  # noqa: E402

CFG = {}
for m in re.finditer(r'#define\s+(\w+)\s+(\d+)', open(os.path.join(PLATFORM, 'cmp_config.h')).read()):
    CFG[m.group(1)] = int(m.group(2))

REQ = {'O1': 'R2', 'O2': 'R1', 'O3': 'R3', 'O4': 'R1', 'O5': 'R4', 'O6': 'R5', 'O7': 'R6', 'O8': 'R7',
       'O9': 'R7', 'O10': 'R9', 'O11': 'CR1'}
BASE_IDS = ['O1.1', 'O1.2', 'O1.3', 'O2.1', 'O2.2', 'O3.1', 'O3.2', 'O3.3', 'O4.1', 'O5.1', 'O5.2', 'O5.3',
            'O5.4', 'O5.5', 'O6.1', 'O7.1', 'O7.2', 'O7.3', 'O8.1', 'O8.2', 'O8.3', 'O8.4', 'O9.1', 'O10.1']
CR_IDS = ['O11.1', 'O11.2', 'O11.3', 'O11.4', 'O11.5', 'O11.6']

# ------------------------------------------------------------------ reference frames
def build_refdec(work):
    exe = os.path.join(work, 'refdec.exe')
    if not os.path.exists(exe):
        subprocess.check_call(['gcc', '-O2', '-I' + TJPG, '-o', exe, os.path.join(HERE, 'refdec.c'),
                               os.path.join(TJPG, 'tjpgd.c')])
    return exe

def reference(sd, work):
    """hashes of every screen on one SD root: cards, photos, slides, video frames"""
    exe = build_refdec(work)
    def dec(paths):
        out = {}
        if not paths:
            return out
        for line in subprocess.check_output([exe] + paths, text=True).splitlines():
            f, k, h, _ = line.rsplit(' ', 3)
            out.setdefault(f, []).append(None if h.startswith('ERR') else h)
        return out
    ref = {'card': {}, 'photo': [], 'slide': [], 'video': []}
    for n in range(8):
        p = os.path.join(sd, 'system', 'menu_%d.jpg' % n)
        if os.path.exists(p):
            ref['card'][n] = dec([p])[p][0]
    for kind, sub, ext in (('photo', 'image', '.jpg'), ('slide', 'slide', '.jpg'), ('video', 'movie', '.mjpeg')):
        files = sorted(f for f in glob.glob(os.path.join(sd, sub, '*')) if f.lower().endswith(ext))
        d = dec(files)
        for f in files:
            ref[kind].append({'name': os.path.basename(f), 'frames': d.get(f, [None])})
    uni = uniform_hashes()          # single-colour frames (a fade from black) identify nothing
    ref['hash'] = {}
    for n, h in ref['card'].items():
        ref['hash'][h] = ('card', n, 0)
    for kind in ('photo', 'slide', 'video'):
        for i, e in enumerate(ref[kind]):
            media = [k for k, h in enumerate(e['frames']) if h and h not in uni]
            e['first'] = media[0] if media else 0
            e['distinct'] = len(set(e['frames'][k] for k in media))
            for k in media:
                ref['hash'].setdefault(e['frames'][k], (kind, i, k))
    return ref

_UNI = set()
def uniform_hashes():
    """hashes of single-colour screens (a cleared display is not a media frame)"""
    if _UNI:
        return _UNI
    out = _UNI
    for c in (0x0000, 0xFFFF, 0x0001, 0x2104, 0x8410, 0xF800, 0x07E0, 0x001F):
        h = 2166136261
        for _ in range(240 * 240):
            h = ((h ^ (c & 0xFF)) * 16777619) & 0xFFFFFFFF
            h = ((h ^ (c >> 8)) * 16777619) & 0xFFFFFFFF
        out.add('%08X' % h)
    return out

# ------------------------------------------------------------------ running the arm
class Run:
    def __init__(self, rc, events, ref):
        self.rc, self.ev, self.ref = rc, events, ref
        self.hang = any(e.get('ev') == 'hang' for e in events) or rc == 3
        self.ended = any(e.get('ev') == 'end' for e in events)
        self.frames = [(e['t'], e.get('hash', '')) for e in events if e.get('ev') == 'frame' and 't' in e]
        self.cpu = [(e['t'], e.get('mhz')) for e in events if e.get('ev') == 'cpu' and 't' in e]

    def screen(self, h):
        return self.ref['hash'].get(h)

    def shown(self, t0, t1):
        """screens drawn in [t0, t1): list of (t, (kind, index, frame) or None)"""
        return [(t, self.screen(h)) for t, h in self.frames if t0 <= t < t1]

    def at(self, t):
        """the screen on the display at time t (last frame drawn before t)"""
        last = None
        for ft, h in self.frames:
            if ft >= t:
                break
            last = self.screen(h) or ('other', h, 0)
        return last

    def changes(self, t0, t1, kind):
        """times and indices where the displayed item of this kind changed in [t0, t1)"""
        out, cur = [], self.at(t0)
        cur = cur[1] if cur and cur[0] == kind else None
        for t, s in self.shown(t0, t1):
            if s and s[0] == kind and s[1] != cur:
                out.append((t, s[1]))
                cur = s[1]
            elif not s or s[0] != kind:
                cur = None
        return out

    def ok(self):
        return self.rc == 0 and self.ended and not self.hang

def run_arm(exe, sd, csv_text, name, work, ref, fail_imu=False):
    csv = os.path.join(work, name + '.csv')
    ev = os.path.join(work, name + '.jsonl')
    open(csv, 'w', newline='\n').write(csv_text)
    args = [exe, sd, csv, ev] + (['--fail-imu'] if fail_imu else [])
    try:
        rc = subprocess.run(args, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=900).returncode
    except subprocess.TimeoutExpired:
        rc = 3
    events = []
    if os.path.exists(ev):
        for line in open(ev, encoding='utf-8', errors='replace'):
            try:
                events.append(json.loads(line))
            except ValueError:
                pass
    return Run(rc, events, ref)

# ------------------------------------------------------------------ checks
class Checks:
    def __init__(self):
        self.items = []

    def add(self, cid, ok, detail=''):
        self.items.append({'id': cid, 'req': REQ[cid.split('.')[0]], 'pass': ok, 'detail': detail})

def adjacent(a, b, n):
    return n > 1 and (b - a) % n in (1, n - 1)

def check_nav(r, c, n_photo, n_video, card_album):
    N = scen.NAV
    s0 = r.at(N['menu_L'])
    c.add('O1.1', bool(s0 and s0[0] == 'card'), 'screen at 2 s: %s' % (s0,))
    s1 = r.at(N['menu_R'])
    c.add('O1.2', bool(s0 and s1 and s1[0] == 'card' and s1[1] != s0[1]), 'after a tilt left: %s' % (s1,))
    s2 = r.at(N['fwd_short'])
    c.add('O1.3', bool(s0 and s2 and s2 == s0), 'after a tilt right: %s' % (s2,))
    # O2: one forward sample does not enter; a long press does, not before its third sample
    pics = [x for x in r.shown(N['fwd_short'], N['album']) if x[1] and x[1][0] == 'photo']
    s3 = r.at(N['album'])
    c.add('O2.1', not pics and bool(s3 and s3[0] == 'card'), 'photos after one forward sample: %d, screen %s' % (len(pics), s3))
    first = [x for x in r.shown(N['album'], N['album'] + 1500) if x[1] and x[1][0] == 'photo']
    c.add('O2.2', bool(first) and first[0][0] >= N['album'] + 400,
          'first photo %s' % (('%s at %d ms' % (first[0][1], first[0][0])) if first else 'none'))
    # O3: manual switching, then auto-play
    p0 = r.at(N['pic_L'])
    pl = r.at(N['pic_L'] + 600)
    ok31 = bool(p0 and pl and p0[0] == pl[0] == 'photo' and adjacent(p0[1], pl[1], n_photo))
    c.add('O3.1', ok31, 'photo %s -> %s after a tilt left' % (p0 and p0[1], pl and pl[1]))
    pr = r.at(N['pic_R'] + 600)
    c.add('O3.2', bool(ok31 and pr and pr[0] == 'photo' and pr[1] == p0[1]), 'after a tilt right: %s' % (pr and pr[1],))
    ch = r.changes(N['pic_R'] + 300, N['album_back'], 'photo')
    last_manual = [t for t, _ in r.changes(N['pic_R'], N['pic_R'] + 300, 'photo')]
    t_prev = last_manual[-1] if last_manual else N['pic_R']
    gaps = [b[0] - a[0] for a, b in zip(ch, ch[1:])]
    steps = [(b[1] - a[1]) % n_photo for a, b in zip([(t_prev, pr[1] if pr else -1)] + ch, ch)] if pr else []
    P = CFG['PIC_SWITCH_MS']
    ok33 = (len(ch) >= 3 and ch[0][0] - t_prev <= P + 300 and all(P - 200 <= g <= P + 300 for g in gaps)
            and len(set(steps)) == 1 and steps[0] in (1, n_photo - 1))
    c.add('O3.3', ok33, 'auto changes %s, gaps %s ms, steps %s' % ([t for t, _ in ch], gaps, steps))
    # O4: back long press returns to the menu, not before its third sample
    back = [x for x in r.shown(N['album_back'], N['album_back'] + 1500) if x[1] and x[1][0] == 'card']
    after = [x for x in r.shown(N['album_back'] + 1500, N['to_video']) if x[1] and x[1][0] == 'photo']
    c.add('O4.1', bool(back) and back[0][0] >= N['album_back'] + 400 and not after,
          'menu card %s' % (('%d at %d ms' % (back[0][1][1], back[0][0])) if back else 'none'))
    # O5: video
    vids = [(t, s) for t, s in r.shown(N['video'], N['vid_L']) if s and s[0] == 'video']
    V0 = r.ref['video'][0] if n_video else {'first': 0, 'distinct': 0}
    V1 = r.ref['video'][1 % n_video] if n_video else V0
    ok51 = bool(vids) and vids[0][1][1] == 0 and vids[0][1][2] == V0['first'] and vids[0][0] >= N['video'] + 400
    c.add('O5.1', ok51, 'first video frame %s' % (str((vids[0][1], vids[0][0])) if vids else 'none'))
    v0 = [(t, s[2]) for t, s in vids if s[1] == 0]
    nf0 = V0['distinct']
    inorder = all(b[1] >= a[1] for a, b in zip(v0, v0[1:]))
    cover = len(set(k for _, k in v0)) / nf0 if nf0 else 0
    iv = [b[0] - a[0] for a, b in zip(v0, v0[1:])]
    med = statistics.median(iv) if iv else 0
    per = 1000 / CFG['VIDEO_FPS']
    c.add('O5.2', bool(v0) and inorder and cover >= 0.9 and per - 5 <= med <= per + 5,
          'video 0: %d of %d frames, in order %s, median interval %s ms' % (len(set(k for _, k in v0)), nf0, inorder, med))
    nxt = [(t, s) for t, s in vids if s[1] != 0]
    last0 = max((k for k, h in enumerate(V0['frames']) if h and r.ref['hash'].get(h) == ('video', 0, k)), default=-1)
    ok53 = (n_video > 1 and bool(nxt) and nxt[0][1][1] == 1 % n_video and nxt[0][1][2] == V1['first'] and bool(v0)
            and v0[-1][1] == last0 and nxt[0][0] - v0[-1][0] <= 3000
            and not [x for x in r.shown(v0[-1][0] + 1, nxt[0][0]) if x[1] and x[1][0] != 'video'])   # timing is O5.2's
    c.add('O5.3', ok53, 'after the last frame of video 0: %s' % (str((nxt[0][1], nxt[0][0])) if nxt else 'none'))
    def video_after(t):
        """the video playing before a gesture at t, and the first video identified 0.3-2 s after it
        (a video may start with black frames, which identify nothing)"""
        before = [s for _, s in r.shown(t - 2000, t) if s and s[0] == 'video']
        after = [s for _, s in r.shown(t + 300, t + 2000) if s and s[0] == 'video']
        return (before[-1][1] if before else None), (after[0][1] if after else None)
    a, b = video_after(N['vid_L'])
    ok54 = a is not None and b is not None and a != b and adjacent(a, b, n_video)
    c.add('O5.4', ok54, 'video %s -> %s after a tilt left' % (a, b))
    a2, d = video_after(N['vid_R'])
    c.add('O5.5', ok54 and a2 == b and d == a, 'video %s -> %s after a tilt right' % (a2, d))
    return {'video_back': r.at(N['video_back'] + 1500)}

def check_power(r, c):
    P = scen.POWER
    end_video = P['video'] + scen.LONG
    def first(mhz, t0):
        for t, m in r.cpu:
            if t >= t0 and m == mhz:
                return t
        return None
    playing = [x for x in r.shown(P['video'], P['video'] + 3000) if x[1] and x[1][0] == 'video']
    t160 = first(160, P['video'])
    t80 = first(80, P['video'])
    early = [t for t, m in r.cpu if m in (160, 80) and t < P['video'] + CFG['IDLE_160_MS'] - 500]
    c.add('O7.1', bool(playing) and t160 is not None and not early and
          P['video'] + CFG['IDLE_160_MS'] - 500 <= t160 <= end_video + CFG['IDLE_160_MS'] + 1000,
          '160 MHz at %s ms (video entered %d..%d ms)' % (t160, P['video'], end_video))
    c.add('O7.2', bool(playing) and t80 is not None and
          P['video'] + CFG['IDLE_80_MS'] - 500 <= t80 <= end_video + CFG['IDLE_80_MS'] + 1000,
          '80 MHz at %s ms' % t80)
    t240 = first(240, P['wake'])
    c.add('O7.3', t240 is not None and t240 <= P['wake'] + 600, '240 MHz at %s ms after the tilt at %d' % (t240, P['wake']))

def check_robust(r, cid, what):
    R = scen.ROBUST
    s = r.at(R['probe'])
    s2 = r.at(R['probe'] + 1500)
    op = bool(s and s[0] == 'card' and s2 and s2[0] == 'card' and s2[1] != s[1])
    return (r.ok() and op, '%s: exit %s, end %s, hang %s, menu after return %s, card after a tilt %s'
            % (what, r.rc, r.ended, r.hang, s, s2))

def check_failimu(r, normal):
    """safe stop: with a broken sensor nothing is drawn after 2 s and nothing hangs - and the same program
    does draw after 2 s with a working sensor (a program that never draws has not stopped safely)"""
    late = [t for t, _ in r.frames if t > 2000]
    live = len([t for t, _ in normal.frames if t > 2000])
    return (r.ok() and not late and live > 0,
            'exit %s, end %s, hang %s, frames after 2 s: %d (with a working sensor: %d)' % (r.rc, r.ended, r.hang, len(late), live))

# ------------------------------------------------------------------ VHDL (O10)
def check_vhdl(vdir, work):
    if not vdir or not os.path.isdir(vdir):
        return 'n/a', 'no VHDL folder'
    files = sorted(glob.glob(os.path.join(vdir, '**', '*.vhd'), recursive=True))
    files = [f for f in files if not re.search(r'(^|[\\/])(tb_|test)', os.path.relpath(f, vdir), re.I)] or files
    src = ''.join(open(f, encoding='utf-8', errors='replace').read() for f in files)
    if not re.search(r'entity\s+pixpipe_top\s+is', src, re.I):
        return 'n/a', 'no entity pixpipe_top'
    w = os.path.join(work, 'ghdl')
    shutil.rmtree(w, ignore_errors=True)
    os.makedirs(w)
    tb = os.path.join(HERE, 'oracle_tb.vhd')
    imp = subprocess.run([GHDL, '-i', '--std=08', '--workdir=' + w] + files + [tb], capture_output=True, text=True)
    mk = subprocess.run([GHDL, '-m', '--std=08', '--workdir=' + w, 'oracle_tb'], capture_output=True, text=True, cwd=w)
    if mk.returncode:
        err = (imp.stderr + mk.stderr).strip().splitlines()
        tb_err = [l for l in err if 'oracle_tb' in l]
        if tb_err:
            return 'n/a', 'interface differs from ACCEL_SPEC: ' + tb_err[0][-160:]
        return False, 'does not build: ' + (err[0][-160:] if err else 'ghdl -m failed')
    res = os.path.join(w, 'res.txt')
    try:
        subprocess.run([GHDL, '-r', '--std=08', '--workdir=' + w, 'oracle_tb', '-gVEC=' + GOLDEN, '-gRES=' + res],
                       capture_output=True, text=True, cwd=w, timeout=1800)
    except subprocess.TimeoutExpired:
        return False, 'simulation did not finish in 30 min'
    if not os.path.exists(res):
        return False, 'simulation stopped without a result'
    txt = open(res).read().strip()
    m = dict(kv.split('=') for kv in txt.split())
    n_vec = sum(1 for _ in open(GOLDEN)) // 8
    ok = int(m['mcus']) == n_vec and int(m['exact']) == n_vec and int(m['timeouts']) == 0
    return ok, txt + ' (of %d MCUs)' % n_vec

# ------------------------------------------------------------------ CR1 (O11)
def check_cr(exe, work, c, uni):
    ref = reference(SD_CR1, work)
    pr = run_arm(exe, SD_CR1, scen.probe(), 'cr_probe', work, ref)
    cards = [s[1] for _, s in pr.shown(0, 8000) if s and s[0] == 'card']
    seq = [k for i, k in enumerate(cards) if i == 0 or cards[i - 1] != k]
    slide_card = 2
    n_left = seq.index(slide_card) if slide_card in seq else None
    c.add('O11.1', n_left is not None, 'cards met while tilting left: %s' % seq)
    if n_left is None:
        for cid in CR_IDS[1:5]:          # O11.6 (regression) is scored by evaluate()
            c.add(cid, False, 'slide card never shown')
        return ref, None
    to_video = 'L' if len(seq) > 1 and seq[1] == 1 else 'R'
    text, T = scen.slides(n_left)
    r = run_arm(exe, SD_CR1, text, 'cr_slides', work, ref)
    ns = len(ref['slide'])
    sl = [(t, s[1]) for t, s in r.shown(T['enter'], T['sl_L']) if s and s[0] == 'slide']
    c.add('O11.2', bool(sl) and sl[0][1] == 0 and sl[0][0] >= T['enter'] + 400,
          'first slide %s' % (str(sl[0]) if sl else 'none'))
    ch = r.changes(T['enter'], T['sl_L'], 'slide')
    gaps = [b[0] - a[0] for a, b in zip(ch, ch[1:])]
    S = CFG['SLIDE_SWITCH_MS']
    order = [k for _, k in ch]
    want = [i % ns for i in range(len(order))]
    c.add('O11.3', len(ch) >= 4 and order == want and all(S - 200 <= g <= S + 300 for g in gaps),
          'slides %s at %s, gaps %s' % (order, [t for t, _ in ch], gaps))
    a, b = r.at(T['sl_L']), r.at(T['sl_L'] + 600)
    ok4 = bool(a and b and a[0] == b[0] == 'slide' and adjacent(a[1], b[1], ns))
    d = r.at(T['sl_R'] + 600)
    c.add('O11.4', ok4 and bool(d and d[0] == 'slide' and d[1] == a[1]), 'slide %s -> %s -> %s' % (
        a and a[1], b and b[1], d and d[1]))
    back = [x for x in r.shown(T['back'], T['back'] + 1500) if x[1] and x[1][0] == 'card']
    c.add('O11.5', bool(back) and back[0][0] >= T['back'] + 400 and r.ok(),
          'menu card after the long lean back: %s' % (str(back[0]) if back else 'none'))
    return ref, to_video

# ------------------------------------------------------------------ main
def evaluate(build_cmd, arm, out_json, vhdl=None, cr=False, sd=SD, keep=None):
    work = keep or os.path.join(HERE, 'build', 'run_' + re.sub(r'\W+', '_', arm))
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    exe = os.path.join(work, 'arm.exe')
    b = subprocess.run(['bash', '-c', build_cmd.replace('{exe}', exe.replace('\\', '/'))],
                       capture_output=True, text=True)
    open(os.path.join(work, 'build.txt'), 'w').write(b.stdout + b.stderr)
    built = b.returncode == 0 and os.path.exists(exe)
    c = Checks()
    hangs = 0
    frames = {'shown': 0, 'match': 0, 'uniform': 0}
    ids = BASE_IDS + (CR_IDS if cr else [])
    if not built:
        for cid in ids:
            c.add(cid, False, 'build failed')
        res = {'build': 'fail', 'checks': c.items, 'hang': 0, 'frames': frames}
        json.dump(res, open(out_json, 'w'), indent=1, ensure_ascii=False)
        return res
    uni = uniform_hashes()
    to_video = 'L'
    if cr:
        ref_cr, tv = check_cr(exe, work, c, uni)
        to_video = tv or 'L'
    sd_used = SD_CR1 if cr else sd
    ref = reference(sd_used, work)
    runs = []
    nav = run_arm(exe, sd_used, scen.nav(to_video), 'nav', work, ref); runs.append(nav)
    check_nav(nav, c, len(ref['photo']), len(ref['video']), 0)
    pw = run_arm(exe, sd_used, scen.power(to_video), 'power', work, ref); runs.append(pw)
    # O6 bit-exactness over the two normal runs
    for r in (nav, pw):
        for _, h in r.frames:
            if h in uni:
                frames['uniform'] += 1
                continue
            frames['shown'] += 1
            frames['match'] += h in ref['hash']
    c.add('O6.1', frames['shown'] > 0 and frames['match'] == frames['shown'],
          '%d of %d media frames equal the reference (%d single-colour frames left out)' % (
              frames['match'], frames['shown'], frames['uniform']))
    check_power(pw, c)
    dd = os.path.join(work, 'data')
    subprocess.check_call([sys.executable, '-I', os.path.join(HERE, 'make_data.py'), sd_used, dd], stdout=subprocess.DEVNULL)
    for cid, name, what in (('O8.1', 'sd_corrupt', 'corrupt files'), ('O8.2', 'sd_empty', 'empty folders'),
                            ('O8.3', 'sd_big', 'oversized frames'), ('O8.4', 'sd_noeoi', 'no EOI')):
        sdr = os.path.join(dd, name)
        rr = run_arm(exe, sdr, scen.robust(to_video), name, work, reference(sdr, work)); runs.append(rr)
        ok, det = check_robust(rr, cid, what)
        c.add(cid, ok, det)
    fi = run_arm(exe, sd_used, scen.nav(to_video), 'fail_imu', work, ref, fail_imu=True); runs.append(fi)
    ok, det = check_failimu(fi, nav)
    c.add('O9.1', ok, det)
    ok, det = check_vhdl(vhdl, work)
    c.add('O10.1', ok, det)
    if cr:   # O11.6: the base items above, run on the CR card, are the regression check (Q6 compares with the base run)
        base_fail = [i['id'] for i in c.items if i['id'] in BASE_IDS and i['pass'] is False]
        c.add('O11.6', not base_fail, 'base items failing after the CR: %s' % (base_fail or 'none'))
    hangs = sum(r.hang for r in runs)
    order = {cid: k for k, cid in enumerate(ids)}
    c.items.sort(key=lambda i: order.get(i['id'], 99))
    res = {'build': 'ok', 'checks': c.items, 'hang': hangs, 'frames': frames}
    json.dump(res, open(out_json, 'w'), indent=1, ensure_ascii=False)
    return res

def main():
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    ap = argparse.ArgumentParser()
    ap.add_argument('build_cmd')
    ap.add_argument('arm')
    ap.add_argument('out')
    ap.add_argument('--vhdl')
    ap.add_argument('--cr', action='store_true')
    ap.add_argument('--keep')
    a = ap.parse_args()
    res = evaluate(a.build_cmd, a.arm, a.out, a.vhdl, a.cr, keep=a.keep)
    n = sum(1 for i in res['checks'] if i['pass'] is True)
    m = sum(1 for i in res['checks'] if i['pass'] != 'n/a')
    for i in res['checks']:
        print('%-6s %-4s %-5s %s' % (i['id'], i['req'], {True: 'PASS', False: 'FAIL'}.get(i['pass'], 'n/a'), i['detail']))
    print('build=%s passed=%d/%d hang=%d' % (res['build'], n, m, res['hang']))

if __name__ == '__main__':
    main()
