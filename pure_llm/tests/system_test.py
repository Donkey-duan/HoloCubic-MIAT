"""system_test.py - system tests of the cube display on the PC platform.

usage: python tests/system_test.py <app.exe> <ref_compare.exe> <data/sd> <work dir>

Generates motion scenarios and damaged SD cards, runs the application (platform/main_neutral.c
+ hal_neutral.c + src/) for each case and checks the event log against the requirements.
Displayed frames are compared with the reference decoder TJpgDec (ref_compare.exe --hash).
Writes <work dir>/system_test_report.txt and returns 1 when a check fails.
"""
import json, os, random, shutil, subprocess, sys

APP, REF, SD, WORK = [os.path.abspath(a) for a in sys.argv[1:5]]
os.makedirs(WORK, exist_ok=True)
REPORT = []
FAILS = 0

# values of platform/cmp_config.h
IMU_PERIOD_MS, PIC_SWITCH_MS, VIDEO_FPS, IDLE_160_MS, IDLE_80_MS = 200, 3000, 20, 90000, 120000


def log(s):
    print(s)
    REPORT.append(s)


def check(name, cond, detail=""):
    global FAILS
    if not cond:
        FAILS += 1
    log("  [%s] %s%s" % ("PASS" if cond else "FAIL", name, ("  -- " + detail) if detail else ""))
    return cond


# ------------------------------------------------------------------ scenario building
class Scen:
    """motion scenario: rows t,ax,ay,az,0,0,0; the sensor keeps the last row"""
    def __init__(self):
        self.rows = [(0, 0, 0, 16384)]
        self.t = 0

    def idle(self, ms):
        self.t += ms
        self.rows.append((self.t, 0, 0, 16384))
        return self

    def tilt(self, ax, ay, samples):
        """holds a tilt so that exactly 'samples' samples (every 200 ms) see it: it starts
        100 ms before a sample instant and ends 100 ms after the last one"""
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

    def write(self, path):
        with open(path, "w") as f:
            for r in self.rows:
                f.write("%d,%d,%d,%d,0,0,0\n" % r)


def run(name, sd, scen, extra=()):
    csv = os.path.join(WORK, name + ".csv")
    ev = os.path.join(WORK, name + ".jsonl")
    scen.write(csv)
    p = subprocess.run([APP, sd, csv, ev] + list(extra), capture_output=True, timeout=600)
    events = []
    with open(ev) as f:
        for line in f:
            line = line.strip()
            if line:
                events.append(json.loads(line))
    log("\n== %s  (exit code %d, %d events)" % (name, p.returncode, len(events)))
    check("run ended normally (no hang, exit 0)", p.returncode == 0 and events and events[-1]["ev"] == "end")
    return events


def frames(ev, tag=None):
    return [e for e in ev if e["ev"] == "frame" and (tag is None or e["tag"] == tag)]


def logs(ev, sub):
    return [e for e in ev if e["ev"] == "log" and sub in e["msg"]]


def ref_hashes(paths):
    out = subprocess.run([REF, "--hash"] + paths, capture_output=True, text=True).stdout.split("\n")
    return [l.split()[1] for l in out if l.strip()]


# reference hashes
IMG = sorted(f for f in os.listdir(os.path.join(SD, "image")) if f.lower().endswith(".jpg"))
IMG_HASH = dict(zip(IMG, ref_hashes([os.path.join(SD, "image", f) for f in IMG])))
MENU_HASH = ref_hashes([os.path.join(SD, "system", "menu_%d.jpg" % i) for i in (0, 1)])
MOV = sorted(os.listdir(os.path.join(SD, "movie")))
MOV_HASH = {m: ref_hashes([os.path.join(SD, "movie", m)]) for m in MOV}

# ------------------------------------------------------------------ 1. menu + album
s = Scen().idle(1000).left().idle(600).right().idle(600).enter().idle(7000)
t_enter = s.t - 7000
s.right().idle(1000).left().idle(600).left().idle(4000).back().idle(1500)
ev = run("t1_menu_album", SD, s)
m = frames(ev)
check("R2 menu card 0 (album) shown at start, bit-exact", m[0]["tag"] == "menu0" and m[0]["hash"] == MENU_HASH[0])
check("R1/R2 TURN_LEFT -> card 1, TURN_RIGHT -> card 0",
      [f["tag"] for f in m[1:3]] == ["menu1", "menu0"] and m[1]["hash"] == MENU_HASH[1])
g = logs(ev, "gesture:")
check("R1 gestures only at sample instants (multiples of %d ms)" % IMU_PERIOD_MS,
      all(e["t"] % IMU_PERIOD_MS == 0 for e in g), str([e["t"] for e in g][:8]))
fwd = [e for e in g if "GO_FORWARD" in e["msg"]]
ups = [e for e in g if e["msg"].endswith(" UP")]
check("R1 forward tilt: 2 short UP samples then GO_FORWARD on the 3rd equal sample",
      len(fwd) == 1 and len(ups) == 2 and ups[1]["t"] < fwd[0]["t"] and fwd[0]["t"] - ups[0]["t"] == 2 * IMU_PERIOD_MS)
ph = frames(ev, "photo")
seq = [IMG.index(next(k for k, v in IMG_HASH.items() if v == f["hash"])) if f["hash"] in IMG_HASH.values() else -1 for f in ph]
check("R3/R5 every photo frame equals the TJpgDec reference image", -1 not in seq and len(seq) > 0, str(seq))
# expected: enter -> 0; auto 3 s -> 1; auto -> 2; right -> 3; left -> 2; left -> 1; auto (backwards) -> 0
check("R3 order: first photo, auto-play, TURN_RIGHT next, TURN_LEFT previous, auto-play keeps direction",
      seq == [0, 1, 2, 3, 2, 1, 0], str(seq))
auto = [ph[i + 1]["t"] - ph[i]["t"] for i in (0, 1)]
check("R3 auto-play interval = PIC_SWITCH_MS (%d ms)" % PIC_SWITCH_MS, all(abs(a - PIC_SWITCH_MS) <= 1 for a in auto), str(auto))
check("R1 back tilt (3 samples) returns to the menu, menu card shown again",
      len(logs(ev, "app: exit album")) == 1 and frames(ev)[-1]["tag"] == "menu0")

# ------------------------------------------------------------------ 2. video
s = Scen().idle(400).left().idle(400).enter().idle(4000)
s.right().idle(3000).left().idle(1000).back().idle(1000)
ev = run("t2_video", SD, s)
vf = frames(ev, "video")
st = logs(ev, "video: start")
check("R4 video starts with the first movie", MOV[0] in st[0]["msg"])
i0 = ev.index(st[0]); i1 = ev.index(st[1])
first = [e["hash"] for e in ev[i0:i1] if e["ev"] == "frame"]
check("R4/R5 frames of movie 1 equal TJpgDec, in order, none missing",
      first == MOV_HASH[MOV[0]][:len(first)] and len(first) == len(MOV_HASH[MOV[0]]), "%d of %d" % (len(first), len(MOV_HASH[MOV[0]])))
ts = [e["t"] for e in ev[i0:i1] if e["ev"] == "frame"]
d = [b - a for a, b in zip(ts, ts[1:])]
check("R4 frame period 1000/%d = %d ms" % (VIDEO_FPS, 1000 // VIDEO_FPS), d and min(d) >= 49 and max(d) <= 51, "min %d max %d" % (min(d), max(d)))
check("R4 end of movie -> next movie starts automatically", MOV[1] in st[1]["msg"] and "end" in ev[i1 - 1]["msg"] if ev[i1 - 1]["ev"] == "log" else MOV[1] in st[1]["msg"])
check("R4 TURN_RIGHT / TURN_LEFT switch movie", len(st) >= 4, str([e["msg"] for e in st]))
check("R4 RETURN -> menu (card 1)", frames(ev)[-1]["tag"] == "menu1")
cpu = [e for e in ev if e["ev"] == "cpu"]
check("R6 no frequency change while gestures keep coming", all(e["mhz"] == 240 for e in cpu), str(cpu))

# ------------------------------------------------------------------ 3. power saving
s = Scen().idle(400).left().idle(400).enter().idle(125000).tilt(0, 2000, 1).idle(2000).back().idle(500)
t_last = s.rows[7][0] if False else None
ev = run("t3_power", SD, s)
g = logs(ev, "gesture: GO_FORWARD")[0]["t"]
cpu = [(e["t"], e["mhz"]) for e in ev if e["ev"] == "cpu"]
log("  cpu events: %s (enter at %d ms)" % (cpu, g))
c160 = [t for t, m_ in cpu if m_ == 160]
c80 = [t for t, m_ in cpu if m_ == 80]
check("R6 160 MHz after %d ms without gesture" % IDLE_160_MS, len(c160) == 1 and abs(c160[0] - g - IDLE_160_MS) <= 60, str(c160))
check("R6 80 MHz after %d ms without gesture" % IDLE_80_MS, len(c80) == 1 and abs(c80[0] - g - IDLE_80_MS) <= 60, str(c80))
shake = [e["t"] for e in ev if e["ev"] == "cpu" and e["mhz"] == 240]
check("R6 a gesture (shake) restores 240 MHz", len(shake) >= 1 and shake[0] > c80[0] if c80 else False, str(shake))
vf = frames(ev, "video")
check("R4 video keeps playing (loops over the movies) during 125 s", len(vf) > 2000, "%d frames" % len(vf))

# ------------------------------------------------------------------ 4. damaged SD card
bad = os.path.join(WORK, "sd_bad")
shutil.rmtree(bad, ignore_errors=True)
for d_ in ("image", "movie", "system"):
    os.makedirs(os.path.join(bad, d_))
rnd = random.Random(7)
def rd(p): return open(os.path.join(SD, p), "rb").read()
def wr(p, b): open(os.path.join(bad, p), "wb").write(b)
p1, p2, p3 = rd("image/photo1.jpg"), rd("image/photo2.jpg"), rd("image/photo3.jpg")
wr("image/a_truncated.jpg", p1[: len(p1) // 2])
wr("image/b_garbage.jpg", bytes(rnd.randrange(256) for _ in range(5000)))
i = p2.find(b"\xff\xc0"); wr("image/c_progressive.jpg", p2[:i] + b"\xff\xc2" + p2[i + 2:])
i = p3.find(b"\xff\xc0"); big = bytearray(p3); big[i + 7:i + 9] = (320).to_bytes(2, "big"); wr("image/d_320wide.jpg", bytes(big))
wr("image/e_empty.jpg", b"")
wr("image/f_ok.jpg", rd("image/photo4.jpg"))
wr("image/g_no_eoi.jpg", rd("image/photo5.jpg")[:-2])
c = bytearray(p1); [c.__setitem__(rnd.randrange(800, len(c) - 2), rnd.randrange(256)) for _ in range(20)]; wr("image/h_bitrot.jpg", bytes(c))
wr("image/readme.txt", b"not a photo")
bf = rd("movie/" + MOV[0])
c = bytearray(bf); [c.__setitem__(rnd.randrange(len(c)), rnd.randrange(256)) for _ in range(60)]
wr("movie/m1_bitrot.mjpeg", bytes(c))
e = bf.find(b"\xff\xd9") + 2
pad = b"\xff\xfe" + (20000).to_bytes(2, "big") + bytes(19998)            # 20 KB COM segment
wr("movie/m2_oversize.mjpeg", bf[:e] + bf[e:e + 2] + pad + bf[e + 2:])     # frame 2 > 16 KB
wr("movie/m3_no_eoi.mjpeg", bf[:-2])
wr("movie/m4_garbage.mjpeg", bytes(rnd.randrange(256) for _ in range(30000)))
wr("movie/m5_cut.mjpeg", bf[: len(bf) // 3])
wr("movie/m6_empty.mjpeg", b"")
for k in (0, 1):
    wr("system/menu_%d.jpg" % k, rd("system/menu_%d.jpg" % k))

s = Scen().idle(400).enter().idle(400)
for _ in range(10):
    s.right().idle(600)
s.back().idle(600).left().idle(400).enter().idle(20000)
for _ in range(7):
    s.right().idle(800)
s.back().idle(1000)
ev = run("t4_bad_sd", bad, s)
al = logs(ev, "album:")
log("  album log: " + " | ".join(e["msg"] for e in al[:12]))
check("R7 album survives truncated / garbage / progressive / too large / empty / bit-rot files",
      len(logs(ev, "app: exit album")) == 1)
check("R7 too-large image refused (no output)", any("d_320wide" in e["msg"] and "too large" in e["msg"] for e in al))
check("R7 progressive JPEG refused", any("c_progressive" in e["msg"] and "unsupported" in e["msg"] for e in al))
# TJpgDec prefetches 16 bits per Huffman code: without the EOI bytes the last MCU cannot be
# read (JDR_INP). The decoder keeps this reference behaviour: 224 of 225 MCUs, no hang.
check("R7/R5 file without EOI: shown like the reference (224 of 225 MCUs), album continues",
      any("g_no_eoi" in e["msg"] and "input ended after 224 MCUs" in e["msg"] for e in al))
okh = [f["hash"] for f in frames(ev, "photo")]
check("R5 the intact photo of the damaged card is bit-exact", IMG_HASH["photo4.jpg"] in okh)
vl = logs(ev, "video:")
log("  video log: " + " | ".join(e["msg"] for e in vl[:14]))
check("R7 oversize MJPEG frame skipped, rest of the movie played",
      any("larger than" in e["msg"] for e in vl) and any("m2_oversize" in e["msg"] and "end, %d frames, 1 skipped" % (len(MOV_HASH[MOV[0]]) - 1) in e["msg"] for e in vl))
check("R7 movie without final EOI: all frames played, then next movie",
      any("m3_no_eoi" in e["msg"] and "end, %d frames" % len(MOV_HASH[MOV[0]]) in e["msg"] for e in vl))
check("R7 garbage / empty / cut movies do not block playback", len(logs(ev, "app: exit video")) == 1)

# only unplayable movies
bad2 = os.path.join(WORK, "sd_badmovie")
shutil.rmtree(bad2, ignore_errors=True)
os.makedirs(os.path.join(bad2, "movie")); os.makedirs(os.path.join(bad2, "system"))
open(os.path.join(bad2, "movie", "x.mjpeg"), "wb").write(bytes(rnd.randrange(256) for _ in range(9000)))
open(os.path.join(bad2, "movie", "y.mjpeg"), "wb").write(b"")
ev = run("t5_unplayable", bad2, Scen().idle(400).left().idle(400).enter().idle(3000))
check("R7 no playable movie -> back to the menu", len(logs(ev, "no playable movie")) == 1 and len(logs(ev, "app: exit video")) == 1)
check("R7 missing menu cards -> plain substitute card, no stop", len(logs(ev, "not usable")) >= 1 and frames(ev)[-1]["tag"] == "menu1")

# empty card
empty = os.path.join(WORK, "sd_empty")
shutil.rmtree(empty, ignore_errors=True); os.makedirs(empty)
ev = run("t6_empty_sd", empty, Scen().idle(400).enter().idle(1000).left().idle(400).enter().idle(1000))
check("R7 no files: album and video refuse to start, menu stays", len(logs(ev, "cannot run")) == 2 and frames(ev)[-1]["tag"] == "menu1")

# ------------------------------------------------------------------ 5. sensor failure
ev = run("t7_fail_imu", SD, Scen().idle(400).enter().idle(3000), ["--fail-imu"])
check("R7 sensor not answering at start -> safe stop", len(logs(ev, "SAFE STOP")) == 1 and frames(ev)[-1]["tag"] == "safe_stop")
check("R7 safe stop: no file access, no app, 80 MHz", not [e for e in ev if e["ev"] == "open"] and [e for e in ev if e["ev"] == "cpu"][-1]["mhz"] == 80)

# ------------------------------------------------------------------ 6. gesture details
# 3 + 3 left turns: back on card 0 (album) with a menu of 2 or 3 cards (CR1 added card 2)
s = Scen().idle(400).tilt(0, 8000, 3).idle(600).tilt(0, 2500, 3).idle(600).tilt(8000, 8000, 3).idle(600).enter().idle(400).tilt(8000, 0, 4).idle(1000)
ev = run("t8_gesture_rules", SD, s)
g = [e["msg"].split(": ")[1] for e in logs(ev, "gesture:")]
log("  gestures: %s" % g)
check("R1 held left tilt repeats TURN_LEFT every sample (original behaviour)", g[:3] == ["TURN_LEFT"] * 3)
check("R1 small roll (|ay| 1000..4000) = SHAKE, ignored by the menu",
      len([f for f in frames(ev) if f["tag"].startswith("menu")]) == 1 + 3 + 3)
check("R1 left/right has priority over forward", g[3:6] == ["TURN_LEFT"] * 3)
check("R1 after a long press the next one needs 2 more samples (enter, then 4 samples in the album)",
      g[6:] == ["UP", "UP", "GO_FORWARD", "UP", "UP", "GO_FORWARD", "UP"], str(g[6:]))
check("R1 GO_FORWARD inside an app is ignored (album keeps running)",
      len(logs(ev, "app: enter album")) == 1 and not logs(ev, "app: exit"))

# ------------------------------------------------------------------ summary
log("\n%d check(s) failed" % FAILS if FAILS else "\nALL SYSTEM CHECKS PASSED")
with open(os.path.join(WORK, "system_test_report.txt"), "w", encoding="utf-8") as f:
    f.write("\n".join(REPORT) + "\n")
sys.exit(1 if FAILS else 0)
