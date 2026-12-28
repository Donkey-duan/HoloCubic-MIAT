"""Write the board's serial output to a file, with PC time stamps (for long BLE / Telegram tests).

usage: python tools/serial_log.py COM9 out/fw_s3_gift_live.log [--seconds 600] [--reset]
Stops after --seconds, or when the file <log>.stop appears.
"""
import argparse, os, sys, time
import serial

ap = argparse.ArgumentParser()
ap.add_argument('port')
ap.add_argument('log')
ap.add_argument('--seconds', type=float, default=600)
ap.add_argument('--reset', action='store_true')
a = ap.parse_args()
s = serial.Serial(a.port, 115200, timeout=0.2)
if a.reset:
    s.dtr = False
    s.rts = True
    time.sleep(0.1)
    s.rts = False
t0 = time.time()
stop = a.log + '.stop'
if os.path.exists(stop):
    os.remove(stop)
part = b''
with open(a.log, 'w', encoding='utf-8') as f:
    while time.time() - t0 < a.seconds and not os.path.exists(stop):
        part += s.read(4096)
        while b'\n' in part:
            line, part = part.split(b'\n', 1)
            f.write('%s | %s\n' % (time.strftime('%H:%M:%S'), line.decode('utf-8', 'replace').rstrip('\r')))
            f.flush()
s.close()
