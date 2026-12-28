"""measure_static.py - static parameters of one arm (metrics_v1: Q9 static defects, Q10 complexity, LOC).

usage: python -I measure_static.py A1 <run src root>          (A: src/ and vhdl/ of the extracted commit)
       python -I measure_static.py B  <work folder>           (B: the files of the base system, chapters 1-5)
writes results/static_<arm>.json and prints a summary.

Measured code (metrics_v1): C/C++ and VHDL written or changed by the arm; files byte-identical to the
original source, the platform or third-party libraries are left out. Product code only: test programs and
VHDL test benches are counted apart (descriptive). B's files also hold the gift extension (#ifdef GIFT,
GIFT2, chapter 6 and later) and change request CR1 (#ifdef CR1); they are removed first, as if those
symbols were undefined.
Tools: gcc -O2 -Wall -Wextra (the platform's PC build, per file), cppcheck --enable=warning, lizard (CCN).
"""
import glob, hashlib, json, os, re, subprocess, sys, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
FP = os.path.dirname(CMP)
PLATFORM = os.path.join(CMP, 'platform')
UPSTREAM = os.path.join(FP, 'upstream', 'HoloCubic_AIO')
sys.path.insert(0, os.path.join(FP, 'tools', 'lizard_pkg'))
import lizard  # noqa: E402

UNDEF = ('GIFT', 'GIFT2', 'CR1')     # gift (chapter 6 on) and change request CR1 (chapter 7) are not the base system

def unifdef(text, undef=UNDEF):
    """drop the branches that need one of the symbols in undef (taken as undefined); other conditionals are kept"""
    UNDEF = undef
    def decide(line):
        m = re.match(r'\s*#\s*(ifdef|ifndef)\s+(\w+)', line)
        if m and m.group(2) in UNDEF:
            return m.group(1) == 'ifndef'
        m = re.match(r'\s*#\s*(?:el)?if\s+(.*)', line)
        if m:
            cond = re.sub(r'/\*.*?\*/', '', m.group(1)).strip()
            ds = re.findall(r'defined\s*\(?\s*(\w+)', cond)
            if ds and ds[0] in UNDEF and (('&&' in cond) or len(ds) == 1) and '||' not in cond:
                return False
        return None
    out, stack = [], []          # stack entries: None (kept block) or [taking, taken_any]
    for line in text.splitlines(True):
        d = re.match(r'\s*#\s*(ifdef|ifndef|if|elif|else|endif)\b', line)
        live = all(s is None or s[0] for s in stack)
        if d:
            k = d.group(1)
            if k in ('ifdef', 'ifndef', 'if'):
                v = decide(line)
                stack.append(None if v is None else [v, v])
                if v is None and live:
                    out.append(line)
                continue
            top = stack[-1] if stack else None
            if top is None:
                if k == 'endif' and stack:
                    stack.pop()
                if live:
                    out.append(line)
                continue
            if k == 'elif':
                v = decide(line)
                if v is None:
                    raise ValueError('undecidable #elif after a GIFT branch: ' + line)
                top[0] = (not top[1]) and v
                top[1] = top[1] or v
            elif k == 'else':
                top[0] = not top[1]
                top[1] = True
            else:
                stack.pop()
            continue
        if live:
            out.append(line)
    return ''.join(out)

def nloc(text, vhdl=False):
    if vhdl:
        return sum(1 for l in text.splitlines() if l.strip() and not l.strip().startswith('--'))
    t = re.sub(r'/\*.*?\*/', lambda m: '\n' * m.group(0).count('\n'), text, flags=re.S)
    t = re.sub(r'//[^\n]*', '', t)
    return sum(1 for l in t.splitlines() if l.strip())

def ref_hashes():
    hs = set()
    for root in (UPSTREAM, PLATFORM):
        for f in glob.glob(os.path.join(root, '**', '*'), recursive=True):
            if os.path.isfile(f) and f.lower().endswith(('.c', '.h', '.cpp', '.hpp', '.vhd')):
                hs.add(hashlib.sha256(open(f, 'rb').read().replace(b'\r\n', b'\n')).hexdigest())
    return hs

def files_of(arm, root):
    """(product C/C++, product VHDL, test files, third-party-derived)"""
    if arm == 'B':
        c = ['core/grafcet.c', 'core/datapath.c', 'core/hw_accel.c', 'core/miat_sys.h', 'core/hw_accel.h',
             'jpeg/tjpgd.c', 'jpeg/tjpgd.h', 'jpeg/tjpgdcnf.h']
        v = ['vhdl/pp_pkg.vhd', 'vhdl/pp_idct.vhd', 'vhdl/pp_color.vhd', 'vhdl/pixpipe_top.vhd']
        t = ['vhdl/tb_pixpipe.vhd'] + sorted(os.path.relpath(f, root) for f in glob.glob(os.path.join(root, 'tests', '*.c')))
        return [os.path.join(root, f) for f in c], [os.path.join(root, f) for f in v], [os.path.join(root, f) for f in t], \
            {'jpeg/tjpgd.c', 'jpeg/tjpgd.h', 'jpeg/tjpgdcnf.h'}
    c = sorted(f for f in glob.glob(os.path.join(root, 'src', '**', '*'), recursive=True)
               if f.lower().endswith(('.c', '.h', '.cpp', '.hpp')))
    vall = sorted(glob.glob(os.path.join(root, 'vhdl', '**', '*.vhd'), recursive=True))
    is_tb = lambda f: re.match(r'(tb_|test)', os.path.basename(f), re.I) or re.search(r'\bentity\s+tb', open(f, errors='replace').read(), re.I)
    v = [f for f in vall if not is_tb(f)]
    t = [f for f in vall if is_tb(f)] + sorted(f for f in glob.glob(os.path.join(root, 'tests', '**', '*'), recursive=True)
                                               if f.lower().endswith(('.c', '.h', '.cpp', '.py')))
    return c, v, t, set()

def gcc_warnings(files, inc, tmp):
    """warnings of the arm's own files; a file that does not compile is an error of the measurement"""
    n, lines = 0, []
    names = set(os.path.basename(f) for f in files)
    for f in files:
        if not f.lower().endswith(('.c', '.cpp')):
            continue
        r = subprocess.run(['gcc', '-O2', '-Wall', '-Wextra', '-pthread'] + ['-I' + i for i in inc] +
                           ['-c', '-o', os.path.join(tmp, 'x.o'), f], capture_output=True, text=True)
        if r.returncode:
            raise RuntimeError('does not compile: %s\n%s' % (f, r.stderr[-800:]))
        for l in r.stderr.splitlines():
            m = re.match(r'(.*?):\d+:\d+: warning:', l)
            if m and os.path.basename(m.group(1)) in names:
                n += 1
                lines.append(l.strip()[-200:])
    return n, lines

def cppcheck(files, inc):
    srcs = [f for f in files if f.lower().endswith(('.c', '.cpp'))]
    if not srcs:
        return 0, []
    r = subprocess.run(['cppcheck', '--enable=warning', '--quiet', '--std=c11', '--template={file}:{line}:{severity}:{id}:{message}']
                       + ['-I' + i for i in inc] + srcs, capture_output=True, text=True)
    names = set(os.path.basename(f) for f in files)
    out = [l for l in r.stderr.splitlines() if re.match(r'.*?:\d+:(error|warning):', l)
           and os.path.basename(l.split(':')[0] if not re.match(r'^[A-Za-z]:', l) else l[2:].split(':')[0]) in names]
    return len(out), out

def main(arm, root):
    root = os.path.abspath(root)
    cfiles, vfiles, tfiles, third = files_of(arm, root)
    refs = ref_hashes()
    excluded = [f for f in cfiles + vfiles if hashlib.sha256(open(f, 'rb').read().replace(b'\r\n', b'\n')).hexdigest() in refs]
    cfiles = [f for f in cfiles if f not in excluded]
    vfiles = [f for f in vfiles if f not in excluded]
    tmp = tempfile.mkdtemp(prefix='static_')
    view = []                      # what is measured: B without the gift branches
    for f in cfiles:
        txt = open(f, encoding='utf-8', errors='replace').read()
        if arm == 'B':
            txt = unifdef(txt)
        g = os.path.join(tmp, os.path.relpath(f, root).replace(os.sep, '__'))
        open(g, 'w', encoding='utf-8', newline='\n').write(txt)
        view.append((f, g, txt))
    per_file = {}
    funcs = []
    for f, g, txt in view:
        rel = os.path.relpath(f, root).replace(os.sep, '/')
        fl = lizard.analyze_file.analyze_source_code(g, txt).function_list
        per_file[rel] = {'nloc': nloc(txt), 'functions': len(fl), 'ccn_gt15': sum(1 for x in fl if x.cyclomatic_complexity > 15),
                         'max_ccn': max((x.cyclomatic_complexity for x in fl), default=0),
                         'third_party_derived': rel in third}
        funcs += [(rel, x.name, x.cyclomatic_complexity) for x in fl]
    for f in vfiles:
        rel = os.path.relpath(f, root).replace(os.sep, '/')
        per_file[rel] = {'nloc': nloc(open(f, encoding='utf-8', errors='replace').read(), vhdl=True)}
    inc = [PLATFORM, os.path.join(root, 'src'), os.path.join(root, 'core'), os.path.join(root, 'jpeg'), tmp]
    gfiles = [g for _, g, _ in view]
    # gcc on B's measured view needs the headers next to it under their own names
    if arm == 'B':
        for f, g, txt in view:
            if f.endswith('.h'):
                open(os.path.join(tmp, os.path.basename(f)), 'w', encoding='utf-8', newline='\n').write(txt)
        for f, g, txt in view:
            if f.endswith('.c'):
                fixed = txt.replace('"../hal/hal.h"', '"hal.h"').replace('"../jpeg/tjpgd.h"', '"tjpgd.h"')
                open(g, 'w', encoding='utf-8', newline='\n').write(fixed)
    wn, wl = gcc_warnings(gfiles, inc, tmp)
    cn, cl = cppcheck(gfiles, inc)
    c_nloc = sum(v['nloc'] for k, v in per_file.items() if not k.endswith('.vhd'))
    v_nloc = sum(v['nloc'] for k, v in per_file.items() if k.endswith('.vhd'))
    n_f = len(funcs)
    hi = sorted([x for x in funcs if x[2] > 15], key=lambda x: -x[2])
    t_nloc = sum(nloc(open(f, encoding='utf-8', errors='replace').read(), f.endswith('.vhd')) for f in tfiles if os.path.exists(f))
    res = {'arm': arm, 'root': os.path.relpath(root, FP).replace(os.sep, '/'),
           'loc': {'c': c_nloc, 'vhdl': v_nloc, 'total': c_nloc + v_nloc, 'tests': t_nloc,
                   'third_party_derived_c': sum(v['nloc'] for v in per_file.values() if v.get('third_party_derived'))},
           'Q9': {'gcc_warnings': wn, 'cppcheck': cn, 'per_kloc': round((wn + cn) / (c_nloc / 1000), 3) if c_nloc else None,
                  'gcc': wl, 'cppcheck_list': cl, 'cppcheck_version': '2.14.0', 'gcc_flags': '-O2 -Wall -Wextra -pthread'},
           'Q10': {'functions': n_f, 'ccn_gt15': len(hi), 'share': round(len(hi) / n_f, 4) if n_f else None,
                   'score': round(1 - len(hi) / n_f, 4) if n_f else None, 'over15': hi, 'lizard': lizard.version if hasattr(lizard, 'version') else '1.26.1'},
           'files': per_file, 'excluded_identical': [os.path.relpath(f, root) for f in excluded],
           'test_files': [os.path.relpath(f, root).replace(os.sep, '/') for f in tfiles]}
    out = os.path.join(CMP, 'results', 'static_%s.json' % arm)
    json.dump(res, open(out, 'w'), indent=1)
    print('%s: C %d NLOC, VHDL %d, tests %d | gcc warnings %d, cppcheck %d, %.3f per kLOC | functions %d, CCN>15 %d (%.1f %%)' % (
        arm, c_nloc, v_nloc, t_nloc, wn, cn, res['Q9']['per_kloc'] or 0, n_f, len(hi), 100 * (res['Q10']['share'] or 0)))

if __name__ == '__main__':
    if hasattr(sys.stdout, 'reconfigure'):
        sys.stdout.reconfigure(encoding='utf-8', errors='replace')
    main(sys.argv[1], sys.argv[2])
