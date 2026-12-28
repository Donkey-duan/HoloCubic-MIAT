"""make_data.py - SD-card roots for the robustness items (R7, O8), made from data/sd at run time.

  sd_corrupt  photo3.jpg: entropy data overwritten; butterfly frame 10: entropy data overwritten
  sd_noeoi    photo2.jpg cut at 60 %; dragon: the last frame cut in half (the file ends inside it)
  sd_big      photo0_big.jpg 320x240; aa_big.mjpeg: a normal frame, a 300 KB frame (5 APP15 segments),
              a 320x320 frame, a normal frame
  sd_empty    /image and /movie exist and are empty
Garbage bytes never contain 0xFF, so no marker (and no false frame start) is created.
usage: python -I make_data.py <data/sd> <out_dir>
"""
import io, os, random, shutil, sys

def frames(b):
    st = [i for i in range(len(b) - 2) if b[i] == 0xFF and b[i + 1] == 0xD8 and b[i + 2] == 0xFF]
    return [b[s:(st[k + 1] if k + 1 < len(st) else len(b))] for k, s in enumerate(st)]

def sos_end(b):
    """offset of the first entropy-coded byte (after the SOS header)"""
    i = 2
    while i < len(b) - 4:
        m, n = b[i + 1], b[i + 2] << 8 | b[i + 3]
        if m == 0xDA:
            return i + 2 + n
        i += 2 + n
    raise ValueError('no SOS')

def garble(b, rng, frac=0.4):
    s = sos_end(b)
    b = bytearray(b)
    for i in range(s + 20, min(len(b) - 2, s + 20 + int((len(b) - s) * frac))):
        b[i] = rng.randrange(0, 255)          # 0..254: never 0xFF
    return bytes(b)

def jpeg_of(img, q=85):
    o = io.BytesIO()
    img.save(o, 'JPEG', quality=q, subsampling=2, optimize=False, progressive=False)
    return o.getvalue()

def main(src, out):
    from PIL import Image
    rng = random.Random(20261217)
    if os.path.isdir(out):
        shutil.rmtree(out)
    mv = sorted(os.listdir(os.path.join(src, 'movie')))
    bfly = [m for m in mv if m.startswith('butterfly')][0]
    drag = [m for m in mv if m.startswith('dragon')][0]
    for name in ('sd_corrupt', 'sd_noeoi', 'sd_big', 'sd_empty'):
        shutil.copytree(src, os.path.join(out, name))
    # corrupt
    d = os.path.join(out, 'sd_corrupt')
    p = os.path.join(d, 'image', 'photo3.jpg'); b = garble(open(p, 'rb').read(), rng); open(p, 'wb').write(b)
    p = os.path.join(d, 'movie', bfly); f = frames(open(p, 'rb').read()); f[10] = garble(f[10], rng)
    open(p, 'wb').write(b''.join(f))
    # no EOI
    d = os.path.join(out, 'sd_noeoi')
    p = os.path.join(d, 'image', 'photo2.jpg'); b = open(p, 'rb').read(); open(p, 'wb').write(b[:int(len(b) * 0.6)])
    p = os.path.join(d, 'movie', drag); f = frames(open(p, 'rb').read()); f[-1] = f[-1][:len(f[-1]) // 2]
    open(p, 'wb').write(b''.join(f))
    # oversized
    d = os.path.join(out, 'sd_big')
    ph = Image.open(os.path.join(src, 'image', 'photo1.jpg')).convert('RGB')
    open(os.path.join(d, 'image', 'photo0_big.jpg'), 'wb').write(jpeg_of(ph.resize((320, 240))))
    f = frames(open(os.path.join(src, 'movie', bfly), 'rb').read())
    pad = b''.join(b'\xFF\xEF' + (65002).to_bytes(2, 'big') + bytes(rng.randrange(0, 255) for _ in range(65000))
                   for _ in range(5))
    huge = f[1][:2] + pad + f[1][2:]
    open(os.path.join(d, 'movie', 'aa_big.mjpeg'), 'wb').write(f[0] + huge + jpeg_of(ph.resize((320, 320))) + f[3])
    # empty folders
    d = os.path.join(out, 'sd_empty')
    for sub in ('image', 'movie'):
        shutil.rmtree(os.path.join(d, sub)); os.makedirs(os.path.join(d, sub))
    print('made', ', '.join(sorted(os.listdir(out))), 'in', out)

if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
