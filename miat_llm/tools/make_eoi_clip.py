"""make_eoi_clip.py - the test card for P4: an MJPEG whose last frame has no end marker.

usage: python -I tools/make_eoi_clip.py          (writes data/sd_eoi/)

The original's readJpegFromFile (upstream mjpeg_decoder.cpp:67) searches for FFD9 in a
while (true) loop and never looks at the return value of file->read(): at the end of a file
whose last frame has no FFD9, read returns 0 for ever and the player hangs. data/sd_eoi is
data/sd with the butterfly clip cut in the middle of a frame, so the case can be replayed. It is the
only film in the folder: the demo's "before" mode replays the film that is playing, and an intact
film must not be the one replayed.
"""
import subprocess, sys
import os
import shutil

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(HERE, '..', 'data', 'sd')
DST = os.path.join(HERE, '..', 'data', 'sd_eoi')
CLIP = 'butterfly_240x240_20fps.mjpeg'

if os.path.isdir(DST):
    shutil.rmtree(DST)
shutil.copytree(SRC, DST)
for n in os.listdir(os.path.join(DST, 'movie')):
    if n != CLIP:
        os.remove(os.path.join(DST, 'movie', n))

p = os.path.join(DST, 'movie', CLIP)
d = open(p, 'rb').read()
ends = []
i = d.find(b'\xff\xd9')
while i >= 0:
    ends.append(i)
    i = d.find(b'\xff\xd9', i + 2)
if len(ends) < 2:
    raise SystemExit('no frames found in ' + CLIP)

# The clip must END inside the scenario, which switches films every ~2 s, so the card keeps
# only WHOLE frames and then part of the next one, with no end marker. The frames come from
# the middle of the film, so a player that hangs is seen frozen in mid-flight.
START, WHOLE = 13, 20
if len(ends) <= START + WHOLE:
    raise SystemExit('clip too short')
first = ends[START - 1] + 2
assert d[first:first + 2] == b'\xff\xd8', 'frame %d does not start with a start marker' % START
keep = ends[START + WHOLE - 1] + 2
tail = (ends[START + WHOLE] - keep) // 2
out = d[first:keep + tail]
assert b'\xff\xd9' not in out[keep:], 'the kept tail still contains an end marker'
open(p, 'wb').write(out)
print('%s: %d frames -> frames %d-%d whole + %d B of an unterminated one (%d B total)'
      % (CLIP, len(ends), START, START + WHOLE - 1, tail, len(out)))
# the copy above replaced data/sd_eoi/system: put the demo's two mode cards back
subprocess.run([sys.executable, '-I', os.path.join(os.path.dirname(os.path.abspath(__file__)), 'make_p4_labels.py')], check=True)
