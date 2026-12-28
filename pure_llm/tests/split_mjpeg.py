"""split_mjpeg.py - writes every Nth frame of .mjpeg files as separate .jpg files
usage: python tests/split_mjpeg.py <out dir> <N> <file.mjpeg>...   (prints the written paths)"""
import os, sys

out, step = sys.argv[1], int(sys.argv[2])
os.makedirs(out, exist_ok=True)
for path in sys.argv[3:]:
    b = open(path, "rb").read()
    base = os.path.splitext(os.path.basename(path))[0]
    k, i = 0, b.find(b"\xff\xd8")
    while i >= 0:
        j = b.find(b"\xff\xd9", i)
        if j < 0:
            break
        if k % step == 0:
            p = os.path.join(out, "%s_%03d.jpg" % (base, k))
            open(p, "wb").write(b[i:j + 2])
            sys.stdout.buffer.write((p.replace("\\", "/") + "\n").encode())   # no \r on Windows
        k += 1
        i = b.find(b"\xff\xd8", j)
