"""cr_diff.py - change-request locality (metrics_v1 Q11) and CR diff size (descriptive) of every arm.

usage: python -I measure/cr_diff.py          -> results/cr_diff.json and a table
Q11 = lines added + deleted by the CR in product files that existed before it (C/C++ sources and headers,
non-testbench VHDL), line-ending-only changes ignored (git diff --ignore-cr-at-eol; A1 and A3 rewrote files
from CRLF to LF, B did too and reverted it); the raw count is kept as Q11_raw. New product files, test files
and documents are listed apart (descriptive).
  A<N>: git diff of llm_only/run<N> from "base result + CR1 inputs" to the CR1 result commit
  B:    git diff of work from the commit before CR1 to the end of CR1 (gift2 branch, #ifdef CR1)
"""
import json, os, re, subprocess

HERE = os.path.dirname(os.path.abspath(__file__))
CMP = os.path.dirname(HERE)
FP = os.path.dirname(CMP)
B_RANGE = ('a5a40ac', 'b917a85')

def numstat(repo, a, b, eol=True):
    """eol=False ignores changes of the line ending only (a file rewritten from CRLF to LF is not a change)"""
    opt = [] if eol else ['--ignore-cr-at-eol']
    out = subprocess.run(['git', '-C', repo, 'diff', '--numstat', '-M'] + opt + [a, b], capture_output=True, text=True).stdout
    files = []
    for l in out.splitlines():
        ad, de, path = l.split('\t', 2)
        existed = subprocess.run(['git', '-C', repo, 'cat-file', '-e', '%s:%s' % (a, path)], capture_output=True).returncode == 0
        files.append({'path': path, 'added': int(ad) if ad != '-' else 0, 'deleted': int(de) if de != '-' else 0, 'existed': existed})
    return files

def kind(arm, path):
    if arm == 'B':
        if re.match(r'(core|jpeg|vhdl)/', path) and path.endswith(('.c', '.h', '.cpp', '.vhd')):
            return 'product'
        return 'doc' if path.endswith('.md') else 'other'
    if path.startswith('build/'):
        return 'output'
    if re.match(r'src/.*\.(c|h|cpp|hpp)$', path):
        return 'product'
    if re.match(r'vhdl/.*\.vhd$', path):
        return 'test' if re.match(r'vhdl/(tb_|test)', path) else 'product'
    if path.startswith('tests/'):
        return 'test' if not path.startswith('tests/results/') else 'output'
    return 'doc' if path.endswith('.md') else 'other'

def main():
    res = {}
    for n in (1, 2, 3):
        repo = os.path.join(CMP, 'llm_only', 'run%d' % n)
        base = subprocess.run(['git', '-C', repo, 'log', '--format=%h', '--grep=base result', '-1'], capture_output=True, text=True).stdout.strip()
        res['A%d' % n] = ('A%d' % n, numstat(repo, base, 'HEAD', False), numstat(repo, base, 'HEAD'))
    W = os.path.join(FP, 'work')
    res['B'] = ('B', numstat(W, *B_RANGE, eol=False), numstat(W, *B_RANGE))
    out = {}
    for arm, (k, files, raw) in res.items():
        for f in files + raw:
            f['kind'] = kind(k, f['path'])
        prod_old = [f for f in files if f['kind'] == 'product' and f['existed']]
        prod_new = [f for f in files if f['kind'] == 'product' and not f['existed']]
        out[arm] = {'Q11_lines': sum(f['added'] + f['deleted'] for f in prod_old),
                    'Q11_raw': sum(f['added'] + f['deleted'] for f in raw if f['kind'] == 'product' and f['existed']),
                    'existing_product_files_changed': len(prod_old),
                    'new_product_files': len(prod_new), 'new_product_lines': sum(f['added'] for f in prod_new),
                    'test_lines': sum(f['added'] + f['deleted'] for f in files if f['kind'] == 'test'),
                    'doc_lines': sum(f['added'] + f['deleted'] for f in files if f['kind'] == 'doc'),
                    'files': [f for f in files if f['kind'] != 'output']}
        o = out[arm]
        print('%-3s Q11 %4d lines (raw %4d) in %d existing product files; new product files %d (%d lines); tests %d; docs %d' % (
            arm, o['Q11_lines'], o['Q11_raw'], o['existing_product_files_changed'], o['new_product_files'], o['new_product_lines'],
            o['test_lines'], o['doc_lines']))
    json.dump(out, open(os.path.join(CMP, 'results', 'cr_diff.json'), 'w'), indent=1)

if __name__ == '__main__':
    main()
