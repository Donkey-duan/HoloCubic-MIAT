"""cube_measure.py - Q7 (board operation) and Q8 (memory) of each arm on the gift cube, 2026-12-27.

usage: python3 measure/cube_measure.py --build B A1_base A2_base A3_base      (no board; also the sizes)
       python3 measure/cube_measure.py <port> B A1_base A2_base A3_base
Same method, formulas and thresholds as k10_measure.py (metrics_v1 Q7, Q8); only the board changes:
platform/cube/hal_cube.cpp instead of platform/k10. Partition table = the gift's, so the gift's own data
stays. Writes results/cube_<arm>.json. fps = frame-counter slope for 35 s <= t <= 75 s of the video."""
import json, os, re, shutil, subprocess, sys, time
HERE = os.path.dirname(os.path.abspath(__file__)); CMP = os.path.dirname(HERE); FP = os.path.dirname(CMP); W = os.path.join(FP, 'work')
sys.path.insert(0, HERE)
import k10_measure as K                                              # sizes(), psram_use(), project()
INI = '''[platformio]
src_dir = {root}
build_dir = {out}
[env:cube]
platform = espressif32@^6.9.0
framework = arduino
board = esp32-s3-devkitc-1
board_upload.flash_size = 16MB
board_build.partitions = {w}/fw/ws/obj_16MB.csv
board_build.arduino.memory_type = qio_opi
upload_speed = 921600
extra_scripts = post:{w}/tools/pio_ch343.py
build_unflags = -Os
build_flags = -O2 -DCORE_DEBUG_LEVEL=0 -DCMP_K10_TRACE {flags}
build_src_filter = -<*> {filt}
'''
def setup(arm):
    if arm == 'B':
        root = FP
        filt = '+<work/core/grafcet.c> +<work/core/datapath.c> +<work/core/hw_accel.c> +<work/jpeg/tjpgd.c> +<cmp/b_adapter/main_b.c> +<cmp/platform/cube/*.cpp> +<cmp/platform/k10/st7789.cpp> +<cmp/platform/k10/files_gen.c>'
        flags = '-I%s/platform' % CMP
    else:
        root = os.path.join(CMP, 'oracle', 'build', arm)
        os.makedirs(os.path.join(root, 'platform', 'cube'), exist_ok=True)
        shutil.copyfile(os.path.join(CMP, 'platform', 'cube', 'hal_cube.cpp'), os.path.join(root, 'platform', 'cube', 'hal_cube.cpp'))
        filt = '+<src/*.c> +<src/*.cpp> +<platform/cube/*.cpp> +<platform/k10/st7789.cpp> +<platform/k10/files_gen.c>'
        flags = '-I%s/platform -Wno-comment -fwrapv' % root
    d = os.path.join(CMP, 'oracle', 'build', 'cube_' + arm)
    os.makedirs(d, exist_ok=True)
    t = os.path.join(CMP, 'oracle', 'build', 'tools'); os.makedirs(t, exist_ok=True)       # pio_ch343.py looks for it next to the project
    shutil.copyfile(os.path.join(W, 'tools', 'esptool_ch343.py'), os.path.join(t, 'esptool_ch343.py'))
    open(os.path.join(d, 'platformio.ini'), 'w').write(INI.format(root=root, out=os.path.join(d, 'pio'), w=W, flags=flags, filt=filt))
    return d
def pio(d, *extra):
    env = {k: v for k, v in os.environ.items() if not k.startswith('PLATFORMIO_BUILD')}
    r = subprocess.run([sys.executable, '-m', 'platformio', 'run', '-j', '4', '-d', d, '-e', 'cube', *extra], capture_output=True, text=True, env=env, errors='replace')
    return r.returncode, r.stdout + r.stderr
def main(a):
    port = None if a[0] == '--build' else a[0]
    for arm in a[1:]:
        d = setup(arm); rc, out = pio(d)
        open(os.path.join(d, 'build.log'), 'w').write(out)
        s = K.sizes(out)
        try: ps = K.psram_use(K.project(arm)[1])
        except (Exception, SystemExit):                      # lizard is not on this computer: the source check of 12/16 stands
            ps = json.load(open(os.path.join(CMP, 'results', 'k10_%s.json' % arm)))['psram_calls']
        res = {'arm': arm, 'board_name': 'gift cube', 'build': 'ok' if rc == 0 else 'fail', 'sizes': s, 'psram_calls': ps}
        if s: res['q8'] = 1 if s['ram_static'] <= 0.5 * s['ram_total'] and not ps else 0
        if port and rc == 0:
            rc, out = pio(d, '-t', 'upload', '--upload-port', port)
            if rc or out.count('Hash of data verified') != 4: sys.exit('%s: upload failed\n%s' % (arm, out[-800:]))
            log = os.path.join(d, 'run.log')
            subprocess.run([sys.executable, os.path.join(W, 'tools', 'cube_cmp_rec.py'), port, log, '80', ''], check=True)
            L = open(log, encoding='utf-8', errors='replace').read()
            rep = [(int(t), int(f), int(h)) for f, t, h in re.findall(r'\[CMP\] frames=(\d+) t=(\d+) heap_min=(\d+)', L)]
            win = [r for r in rep if 35000 <= r[0] <= 75000]
            fps = round((win[-1][1] - win[0][1]) * 1000 / (win[-1][0] - win[0][0]), 2) if len(win) > 1 else None
            boots = '[CMP] board cube' in L
            res['board'] = {'upload': 'ok', 'boots': boots, 'displays': bool(rep) and rep[-1][1] > 0, 'reports': rep, 'fps_35_110s': fps,
                            'heap_min': min((r[2] for r in rep), default=None), 'q7': round(0.5 + 0.5 * min((fps or 0) / 20, 1), 3) if boots and rep else 0.0}
        json.dump(res, open(os.path.join(CMP, 'results', 'cube_%s.json' % arm), 'w'), indent=1)
        print(arm, res['build'], s, 'psram', ps, 'q8', res.get('q8'), {k: res.get('board', {}).get(k) for k in ('boots', 'displays', 'fps_35_110s', 'q7')}, flush=True)
main(sys.argv[1:])
