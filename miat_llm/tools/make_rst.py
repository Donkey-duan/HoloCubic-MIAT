"""make_rst.py - test data with restart intervals, so one frame can be decoded by two workers.

usage: python -I tools/make_rst.py       (writes data/sd_rst/)

A JPEG scan is only sequential inside a restart interval: at an RSTn marker the DC predictors
are reset and the bit stream is byte aligned, so every interval is self-contained. Encoding one
restart per MCU row costs about 0.2% of the file and makes the entropy stage splittable.
"""
import io
import os

from PIL import Image

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'data', 'sd')
DST = os.path.join(HERE, '..', 'data', 'sd_rst')

def rst_count(d):
    return sum(d.count(bytes([0xFF, 0xD0 + i])) for i in range(8))

os.makedirs(os.path.join(DST, 'image'), exist_ok=True)
os.makedirs(os.path.join(DST, 'movie'), exist_ok=True)

# one still, for the correctness test
im = Image.open(os.path.join(SRC, 'image', 'photo1.jpg')).convert('RGB').resize((240, 240))
b = io.BytesIO()
im.save(b, 'JPEG', quality=90, subsampling=2, restart_marker_rows=1)
open(os.path.join(DST, 'image', 'photo1.jpg'), 'wb').write(b.getvalue())
print('image/photo1.jpg: %d B, %d restart markers' % (len(b.getvalue()), rst_count(b.getvalue())))

# the dragon film, re-encoded frame by frame with one restart per MCU row
src = open(os.path.join(SRC, 'movie', 'dragon_240x240_20fps.mjpeg'), 'rb').read()
out, flat, n, pos, plain = bytearray(), bytearray(), 0, 0, 0
while True:
    e = src.find(b'\xff\xd9', pos)
    if e < 0:
        break
    frame = src[pos:e + 2]
    plain += len(frame)
    fi = Image.open(io.BytesIO(frame)).convert('RGB')
    b = io.BytesIO()
    fi.save(b, 'JPEG', quality=90, subsampling=2, restart_marker_rows=1)
    out += b.getvalue()
    b2 = io.BytesIO()
    fi.save(b2, 'JPEG', quality=90, subsampling=2)      # same quality, no restarts: the control
    flat += b2.getvalue()
    n += 1
    pos = e + 2
open(os.path.join(DST, 'movie', 'dragon_240x240_20fps.mjpeg'), 'wb').write(bytes(out))
open(os.path.join(DST, 'movie', 'dragon_norst_240x240_20fps.mjpeg'), 'wb').write(bytes(flat))
print('movie/dragon: %d frames, with restarts %d B, control without %d B (+%.2f%%)'
      % (n, len(out), len(flat), 100.0 * (len(out) - len(flat)) / len(flat)))
print('(the originals are %d B at their own quality; both files here are re-encoded at q90,'
      ' so only compare them with each other)' % plain)
