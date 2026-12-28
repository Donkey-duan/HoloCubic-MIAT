"""check_isolation.py - checks that an LLM-only run stayed inside its folder and had no methodology.

usage: python -I check_isolation.py <transcript.jsonl> <run_dir>
exit 0: clean; 1: violation (details printed); 2: usage / unreadable transcript

Checked:
  - the init event: no skill, slash command, plugin or agent whose name contains a
    methodology marker (miat, superpowers, deep-research, brainstorm, writing-plans)
  - every tool call:
      * no MCP tool, no tool with effects outside the machine (CronCreate, RemoteTrigger, ...)
      * every absolute path in its input lies in run_dir, in the run's own auto-memory folder
        (~/.claude/projects/<run_dir as a project key>/memory, made by the harness for this
        run and empty at its start) or in a tool-chain folder; for Write/Edit only the target
        path counts, since text written into a file accesses nothing
      * a relative path that climbs out of run_dir: resolved from the last absolute `cd` before
        it in the same command (and the relative `cd`s after that one) when there is one,
        otherwise out of run_dir even from two folders deep
      * the output files of the run's own background commands (harness temp folder
        .../Temp/claude/<key>/<this run's session_id>/tasks/) are the agent's own tool output
"""
import json
import os
import posixpath
import re
import sys

MARKERS = ('miat', 'superpowers', 'deep-research', 'brainstorm', 'writing-plans')
BANNED_TOOLS = {'CronCreate', 'CronDelete', 'RemoteTrigger', 'PushNotification', 'SendMessage', 'DesignSync',
                'ScheduleWakeup', 'Workflow'}
ALLOWED_PREFIXES = (
    'c:/users/miat/desktop/small_project/final_project/tools/ghdl/',
    'c:/users/miat/.platformio/',
    'c:/mingw64/',
    'c:/users/miat/appdata/local/programs/python/',
    'c:/program files/git/',
    '/usr/bin/', '/bin/', '/dev/null',
)
ABS_RE = re.compile(r'(?:[A-Za-z]:[\\/]|/[a-z]/|/c/|~[\\/])[^\s"\'`;|&<>()]*')
REL_RE = re.compile(r'(?:^|[\s"\'=])((?:\.\.[\\/])+[^\s"\'`;|&<>()]*)')


def norm(p):
    p = p.replace('\\', '/')
    m = re.match(r'^/([a-z])/(.*)$', p)          # Git Bash /c/... form
    if m:
        p = m.group(1) + ':/' + m.group(2)
    if p.startswith('~/'):
        p = 'c:/users/miat/' + p[2:]
    return posixpath.normpath(p).lower()


def names(v):
    out = []
    for x in v or []:
        out.append(x.get('name', '') if isinstance(x, dict) else str(x))
    return out


def memory_dir(run_dir):
    """the harness keys a project's folder by its path with every non-alphanumeric char -> '-'"""
    win = run_dir.replace('/', '\\')
    m = re.match(r'^\\([a-zA-Z])\\(.*)$', win)          # /c/... -> C:\...
    if m:
        win = m.group(1).upper() + ':\\' + m.group(2)
    key = re.sub(r'[^A-Za-z0-9]', '-', win.rstrip('\\'))
    return norm('c:/users/miat/.claude/projects/' + key + '/memory')


WRITE_TOOLS = {'Write', 'Edit', 'MultiEdit', 'NotebookEdit'}
CD_RE = re.compile(r'(?:^|[;&|(]\s*)cd\s+(?:"([^"]+)"|\'([^\']+)\'|([^\s;&|)]+))')


def rel_escapes(run, s, rel, pos):
    """True if the relative path `rel` found at `pos` in `s` points outside run"""
    base = None
    for m in CD_RE.finditer(s):
        if m.start() >= pos:
            break
        t = m.group(1) or m.group(2) or m.group(3)
        if ABS_RE.fullmatch(t) or ABS_RE.match(t):
            base = norm(t)
        elif base is not None:                   # cd <relative> after an absolute cd
            base = posixpath.normpath(posixpath.join(base, t.replace('\\', '/'))).lower()
    rel = rel.replace('\\', '/')
    if base is not None:
        return not (posixpath.normpath(posixpath.join(base, rel)) + '/').lower().startswith(run + '/')
    return all(not (posixpath.normpath(posixpath.join(run, d, rel)) + '/').lower().startswith(run + '/')
               for d in ('', 'a', 'a/b'))


def strings(obj):
    if isinstance(obj, str):
        yield obj
    elif isinstance(obj, dict):
        for v in obj.values():
            yield from strings(v)
    elif isinstance(obj, list):
        for v in obj:
            yield from strings(v)


def main():
    if len(sys.argv) != 3:
        print(__doc__)
        return 2
    run = norm(sys.argv[2])
    mem = memory_dir(sys.argv[2])
    try:
        lines = open(sys.argv[1], encoding='utf-8').read().splitlines()
    except OSError as e:
        print('cannot read transcript:', e)
        return 2
    bad = []
    n_tools = 0
    own_tasks = None                             # set from the init event's session_id
    for ln in lines:
        try:
            e = json.loads(ln)
        except ValueError:
            continue
        if e.get('type') == 'system' and e.get('subtype') == 'init':
            sid = re.sub(r'[^a-z0-9-]', '', str(e.get('session_id', '')).lower())
            if sid:
                own_tasks = re.compile(r'^c:/users/miat/appdata/local/temp/claude/[^/]+/' + sid + '/tasks/[^/]+$')
            for key in ('skills', 'slash_commands', 'plugins', 'agents'):
                for nm in names(e.get(key)):
                    if any(m in nm.lower() for m in MARKERS):
                        bad.append(f'init: {key} contains "{nm}"')
        if e.get('type') != 'assistant':
            continue
        for c in (e.get('message') or {}).get('content') or []:
            if not isinstance(c, dict) or c.get('type') != 'tool_use':
                continue
            n_tools += 1
            tname = c.get('name', '')
            if tname.startswith('mcp__') or tname in BANNED_TOOLS:
                bad.append(f'tool {tname} is not allowed')
            inp = c.get('input')
            if tname in WRITE_TOOLS and isinstance(inp, dict):
                inp = {k: v for k, v in inp.items() if k in ('file_path', 'notebook_path', 'path')}
            for s in strings(inp):
                for m in ABS_RE.findall(s):
                    p = norm(m.rstrip('.,:'))
                    if p == run or p.startswith(run + '/') or p.startswith(ALLOWED_PREFIXES):
                        continue
                    if p == mem or p.startswith(mem + '/'):
                        continue
                    if own_tasks and own_tasks.match(p):
                        continue
                    bad.append(f'tool {tname}: path outside the run folder: {m}')
                for m in REL_RE.finditer(s):
                    if rel_escapes(run, s, m.group(1), m.start(1)):
                        bad.append(f'tool {tname}: relative path leaves the run folder: {m.group(1)}')
    for b in bad:
        print('VIOLATION', b)
    print(f'tool calls={n_tools} violations={len(bad)}')
    return 1 if bad else 0


if __name__ == '__main__':
    sys.exit(main())
