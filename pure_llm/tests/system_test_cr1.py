"""system_test_cr1.py - system tests of change request CR1 (slideshow) on the PC platform.

usage: python tests/system_test_cr1.py <app.exe> <ref_compare.exe> <data/sd_cr1> <work dir> <baseline dir>
  <baseline dir>: tests/results/baseline_before_cr1 (album / video logs recorded before CR1)
Writes <work dir>/system_test_cr1_report.txt, returns 1 when a check fails.
"""
import json, os, shutil, subprocess, sys

APP, REF, SD, WORK, BASE = [os.path.abspath(a) for a in sys.argv[1:6]]
os.makedirs(WORK, exist_ok=True)
IMU_PERIOD_MS, SLIDE_SWITCH_MS = 200, 5000            # platform/cmp_config.h
REPORT, FAILS = [], 0


def log(s):
    print(s)
    REPORT.append(s)


def check(name, cond, detail=""):
    global FAILS
    FAILS += not cond
    log("  [%s] %s%s" % ("PASS" if cond else "FAIL", name, ("  -- " + detail) if detail else ""))


class Scen:                                          # same helper as system_test.py
    def __init__(self):
        self.rows, self.t = [(0, 0, 0, 16384)], 0

    def idle(self, ms):
        self.t += ms
        self.rows.append((self.t, 0, 0, 16384))
        return self

    def tilt(self, ax, ay, samples):
        start = (self.t // IMU_PERIOD_MS + 1) * IMU_PERIOD_MS - 100
        if start < self.t:
            start += IMU_PERIOD_MS
        self.rows.append((start, ax, ay, 16384))
        self.t = start + samples * IMU_PERIOD_MS
        self.rows.append((self.t, 0, 0, 16384))
        return self

    def left(self):  return self.tilt(0, 8000, 1)
    def right(self): return self.tilt(0, -8000, 1)
    def enter(self): return self.tilt(8000, 0, 3)
    def back(self):  return self.tilt(-8000, 0, 3)

    def write(self, p):
        with open(p, "w") as f:
            for r in self.rows:
                f.write("%d,%d,%d,%d,0,0,0\n" % r)


def run_csv(name, sd, csv, extra=()):
    ev = os.path.join(WORK, name + ".jsonl")
    p = subprocess.run([APP, sd, csv, ev] + list(extra), capture_output=True, timeout=600)
    events = [json.loads(l) for l in open(ev) if l.strip()]
    log("\n== %s  (exit code %d, %d events)" % (name, p.returncode, len(events)))
    check("run ended normally (no hang, exit 0)", p.returncode == 0 and events[-1]["ev"] == "end")
    return events


def run(name, sd, scen):
    csv = os.path.join(WORK, name + ".csv")
    scen.write(csv)
    return run_csv(name, sd, csv)


def frames(ev, tag=None): return [e for e in ev if e["ev"] == "frame" and (tag is None or e["tag"] == tag)]
def logs(ev, sub): return [e for e in ev if e["ev"] == "log" and sub in e["msg"]]


def ref_hashes(paths):
    out = subprocess.run([REF, "--hash"] + paths, capture_output=True, text=True).stdout.split("\n")
    return [l.split()[1] for l in out if l.strip()]


SLIDES = sorted(f for f in os.listdir(os.path.join(SD, "slide")) if f.lower().endswith(".jpg"))
SL_HASH = ref_hashes([os.path.join(SD, "slide", f) for f in SLIDES])
MENU_HASH = ref_hashes([os.path.join(SD, "system", "menu_%d.jpg" % i) for i in (0, 1, 2)])


def seq(ev, tag="slide"):
    return [SL_HASH.index(f["hash"]) if f["hash"] in SL_HASH else -1 for f in frames(ev, tag)]


# ------------------------------------------------------------------ c1: menu + automatic slideshow
s = Scen().idle(400).left().idle(400).left().idle(400).enter().idle(26000).back().idle(600)
ev = run("c1_slideshow", SD, s)
m = frames(ev)
check("menu: TURN_LEFT twice -> card 2, bit-exact with TJpgDec (menu_2.jpg)",
      [f["tag"] for f in m[:3]] == ["menu0", "menu1", "menu2"] and m[2]["hash"] == MENU_HASH[2])
sq = seq(ev)
check("slides shown in name order, wrap to the first after the last, every frame bit-exact",
      sq == [0, 1, 2, 3, 0, 1], str(sq))
ts = [f["t"] for f in frames(ev, "slide")]
d = [b - a for a, b in zip(ts, ts[1:])]
check("interval = SLIDE_SWITCH_MS (%d ms)" % SLIDE_SWITCH_MS, all(abs(x - SLIDE_SWITCH_MS) <= 1 for x in d), str(d))
ent = logs(ev, "gesture: GO_FORWARD")[0]["t"]
check("first slide shown immediately on entering", ts[0] == ent, "%d / %d" % (ts[0], ent))
check("back tilt held (RETURN) -> menu, card 2 shown again",
      len(logs(ev, "app: exit slide")) == 1 and m[-1]["tag"] == "menu2" and m[-1]["hash"] == MENU_HASH[2])
check("the slideshow does not change the CPU frequency", not [e for e in ev if e["ev"] == "cpu"])

# ------------------------------------------------------------------ c2: manual changes
s = Scen().idle(400).right().idle(400).enter().idle(2000)       # menu: right from card 0 -> card 2
s.right().idle(5600)        # -> 1 ; auto 5 s after the manual change -> 2
s.left().idle(5600)         # -> 1 ; auto stays forward -> 2
s.left().idle(400).left().idle(400).left().idle(1000)   # -> 1, 0, 3 (wrap backwards)
s.back().idle(500)
ev = run("c2_manual", SD, s)
check("menu: TURN_RIGHT from card 0 wraps to card 2", frames(ev)[1]["tag"] == "menu2")
sq = seq(ev)
check("TURN_RIGHT next, TURN_LEFT previous, automatic order stays forward, wrap both ways",
      sq == [0, 1, 2, 1, 2, 1, 0, 3], str(sq))
fr = frames(ev, "slide")
g = [e["t"] for e in logs(ev, "gesture: TURN_")]
check("after a manual change the next automatic change comes SLIDE_SWITCH_MS later",
      fr[2]["t"] - fr[1]["t"] == SLIDE_SWITCH_MS and fr[4]["t"] - fr[3]["t"] == SLIDE_SWITCH_MS,
      "%d, %d" % (fr[2]["t"] - fr[1]["t"], fr[4]["t"] - fr[3]["t"]))
check("manual change at the gesture sample", fr[1]["t"] == g[1] and fr[3]["t"] == g[2])

# ------------------------------------------------------------------ c3: menu wraps over 3 cards
s = Scen().idle(400)
for _ in range(3):
    s.left().idle(400)
for _ in range(3):
    s.right().idle(400)
ev = run("c3_menu_cycle", SD, s)
check("menu cycle left 0-1-2-0, right 0-2-1-0",
      [f["tag"] for f in frames(ev)] == ["menu0", "menu1", "menu2", "menu0", "menu2", "menu1", "menu0"])

# ------------------------------------------------------------------ c4: album and video unchanged
for n in ("t1_menu_album", "t2_video", "t3_power"):
    ev = run_csv("c4_" + n, SD, os.path.join(BASE, n + ".csv"))
    old = [e for e in (json.loads(l) for l in open(os.path.join(BASE, n + ".jsonl")) if l.strip())
           if not (e["ev"] == "log" and e["msg"].startswith("cube: start"))]
    new = [e for e in ev if not (e["ev"] == "log" and e["msg"].startswith("cube: start"))]
    check("%s on sd_cr1: event log identical to the log recorded before CR1 (%d events)" % (n, len(old)), old == new)

# ------------------------------------------------------------------ c5: damaged / missing slides
bad = os.path.join(WORK, "sd_cr1_bad")
shutil.rmtree(bad, ignore_errors=True)
shutil.copytree(SD, bad)
s1 = open(os.path.join(SD, "slide", SLIDES[0]), "rb").read()
open(os.path.join(bad, "slide", "slide_01b_cut.jpg"), "wb").write(s1[: len(s1) // 2])
open(os.path.join(bad, "slide", "slide_02b_empty.jpg"), "wb").write(b"")
open(os.path.join(bad, "slide", "slide_03b_garbage.jpg"), "wb").write(bytes(range(256)) * 20)
open(os.path.join(bad, "slide", "notes.txt"), "wb").write(b"not a slide")
os.remove(os.path.join(bad, "system", "menu_2.jpg"))
s = Scen().idle(400).right().idle(400).enter().idle(36000).back().idle(500)
ev = run("c5_bad_slides", bad, s)
sl = logs(ev, "slide: ")
log("  slide log: " + " | ".join(e["msg"] for e in sl[:8]))
check("missing menu_2.jpg -> substitute card, menu still works", len(logs(ev, "card 2 not usable")) >= 1 and frames(ev)[1]["tag"] == "menu2")
check("cut / empty / garbage slides: logged, the show goes on every 5 s, the good ones are bit-exact",
      [e["msg"].split(": ")[1] for e in sl][:7] == ["/slide/slide_01.jpg", "/slide/slide_01b_cut.jpg",
       "/slide/slide_02.jpg", "/slide/slide_02b_empty.jpg", "/slide/slide_03.jpg", "/slide/slide_03b_garbage.jpg",
       "/slide/slide_04.jpg"] and [x for x in seq(ev) if x >= 0][:4] == [0, 1, 2, 3])
check("non-.jpg file ignored", not logs(ev, "notes.txt"))
check("back to the menu at the end", len(logs(ev, "app: exit slide")) == 1)

none = os.path.join(WORK, "sd_cr1_noslide")
shutil.rmtree(none, ignore_errors=True)
shutil.copytree(SD, none)
shutil.rmtree(os.path.join(none, "slide"))
ev = run("c6_no_slide", none, Scen().idle(400).right().idle(400).enter().idle(1000))
check("no /slide folder: the slideshow does not start, menu (card 2) stays",
      len(logs(ev, "slide: no slide in /slide")) == 1 and len(logs(ev, "cannot run")) == 1 and frames(ev)[-1]["tag"] == "menu2")

# ------------------------------------------------------------------ summary
log("\n%d check(s) failed" % FAILS if FAILS else "\nALL CR1 CHECKS PASSED")
with open(os.path.join(WORK, "system_test_cr1_report.txt"), "w", encoding="utf-8") as f:
    f.write("\n".join(REPORT) + "\n")
sys.exit(1 if FAILS else 0)
