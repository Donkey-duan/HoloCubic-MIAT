"""compare_logs.py - regression check of CR1 (album and video must not change).

The scenarios of the system test were recorded with the program before CR1:
tests/results/baseline_before_cr1/<name>.csv + <name>.jsonl. This script replays every
baseline .csv with the current program on the same SD content and compares the event logs
event by event (time, file opens, frame hashes, CPU frequency, log messages).
Ignored: the start-up banner (it now also lists the slideshow).

usage: python tests/compare_logs.py <app.exe> <baseline dir> <systest work dir> <out dir>
  <systest work dir> holds the damaged SD cards made by system_test.py (sd_bad, ...)
Prints, per scenario, IDENTICAL or the first differing event."""
import json, os, subprocess, sys

app, base, work, out = [os.path.abspath(a) for a in sys.argv[1:5]]
os.makedirs(out, exist_ok=True)
SD = {"t4_bad_sd": os.path.join(work, "sd_bad"), "t5_unplayable": os.path.join(work, "sd_badmovie"),
      "t6_empty_sd": os.path.join(work, "sd_empty")}
EXTRA = {"t7_fail_imu": ["--fail-imu"]}


def load(p):
    res = []
    for line in open(p):
        if line.strip():
            e = json.loads(line)
            if e["ev"] == "log" and e["msg"].startswith("cube: start"):
                continue
            res.append(e)
    return res


same = 0
names = sorted(f[:-4] for f in os.listdir(base) if f.endswith(".csv"))
for n in names:
    ev = os.path.join(out, n + ".jsonl")
    subprocess.run([app, SD.get(n, os.path.abspath("data/sd")), os.path.join(base, n + ".csv"), ev] + EXTRA.get(n, []),
                   capture_output=True, timeout=600)
    a, b = load(os.path.join(base, n + ".jsonl")), load(ev)
    if a == b:
        same += 1
        print("%-18s IDENTICAL (%d events)" % (n, len(a)))
        continue
    i = next((k for k in range(min(len(a), len(b))) if a[k] != b[k]), min(len(a), len(b)))
    print("%-18s DIFFERENT at event %d of %d/%d:" % (n, i, len(a), len(b)))
    print("    before: %s" % (json.dumps(a[i]) if i < len(a) else "(end)"))
    print("    now:    %s" % (json.dumps(b[i]) if i < len(b) else "(end)"))
print("%d of %d scenarios identical" % (same, len(names)))
