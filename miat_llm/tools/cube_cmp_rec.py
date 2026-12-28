"""cube_cmp_rec.py - reset the cube, send one command, keep what it prints.
usage: python3 tools/cube_cmp_rec.py <port> <log> <seconds> <command or ''> [stop when a line matches]"""
import re, sys, time
import serial
port, log, secs, cmd = sys.argv[1], sys.argv[2], float(sys.argv[3]), sys.argv[4]
stop = re.compile(sys.argv[5]) if len(sys.argv) > 5 and sys.argv[5] else None
s = serial.Serial(None, 115200, timeout=0.2)
s.port = port; s.dtr = False; s.rts = False; s.open()
s.rts = True; time.sleep(0.1); s.rts = False                    # EN low, then high: a clean start
out = open(log, 'w', encoding='utf-8')
buf, t0, sent, end = b'', time.time(), False, None
while time.time() - t0 < secs:
    buf += s.read(4096)
    *lines, buf = buf.split(b'\n')
    for l in lines:
        t = l.decode('utf-8', 'replace').rstrip('\r')
        out.write(time.strftime('%H:%M:%S') + ' | ' + t + '\n')
        if cmd and not sent and '[U] ready' in t:
            time.sleep(0.2); s.write((cmd + '\n').encode()); sent = True; t0 = time.time()
        if stop and stop.search(t) and end is None: end = time.time() + 1.5
    if end and time.time() > end: break
out.close()
if cmd and not sent: print('the command was never sent')
