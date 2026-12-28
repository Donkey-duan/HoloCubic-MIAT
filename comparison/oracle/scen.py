"""scen.py - gesture traces for the oracle (platform/README.md: lines t_ms,ax,ay,az,gx,gy,gz).

Axes follow platform/hal.h: acc[0] > 0 top towards the viewer (forward), acc[1] > 0 tilted left,
acc[2] gravity at rest; 16384 LSB/g. A tilt is 0.61 g on one axis (37.6 degrees), far past any
reasonable threshold (the original uses 4000 and 5000 LSB).

Timing (R1: sampling every 200 ms, long press = 3 equal samples in a row):
- a short tilt lasts 200 ms, so a 200 ms sampler sees it exactly once, whatever its phase;
- a long press lasts 700 ms: 3 or 4 samples, never fewer than 3;
- gestures are at least 1 s apart (5 rest samples), so no history carries over.
These are the only assumptions; nothing here comes from either arm's code.
"""
T = 10000
REST = (0, 0, 16384)
POSE = {'L': (0, T, 12978), 'R': (0, -T, 12978), 'F': (T, 0, 12978), 'B': (-T, 0, 12978)}
SHORT, LONG = 200, 700

def other(d):
    return 'R' if d == 'L' else 'L'

def trace(gestures, end_ms):
    """gestures: list of (t_ms, 'L'|'R'|'F'|'B', 'short'|'long') -> CSV text"""
    rows = [(0,) + REST]
    for t, d, kind in sorted(gestures):
        rows.append((t,) + POSE[d])
        rows.append((t + (LONG if kind == 'long' else SHORT),) + REST)
    rows.append((end_ms,) + REST)
    return ''.join('%d,%d,%d,%d,0,0,0\n' % r for r in rows)

# ---------------------------------------------------------------- base scenarios (V = tilt from album card to video card)
def nav(V='L'):
    """O1-O6: menu, album, photos, auto-play, return, video, switching, return"""
    g = [(2000, 'L', 'short'), (4000, 'R', 'short'),            # O1 menu
         (6000, 'F', 'short'),                                    # O2 one forward sample: stays in the menu
         (8000, 'F', 'long'),                                     # O2 enter the album
         (9500, 'L', 'short'), (10500, 'R', 'short'),             # O3 manual switching
         (21000, 'B', 'long'),                                    # O4 back to the menu (O3 auto-play before)
         (23000, V, 'short'), (25000, 'F', 'long'),               # O5 enter video
         (31000, 'L', 'short'), (32500, 'R', 'short'),            # O5 switch videos (the second test video
         (34500, 'B', 'long')]                                    #   starts with 25 black frames: switch later)
    return trace(g, 37000)

NAV = {'menu_L': 2000, 'menu_R': 4000, 'fwd_short': 6000, 'album': 8000, 'pic_L': 9500, 'pic_R': 10500,
       'album_back': 21000, 'to_video': 23000, 'video': 25000, 'vid_L': 31000, 'vid_R': 32500, 'video_back': 34500}

def power(V='L'):
    """O7: enter video at 4 s, no gesture for 125 s, then one tilt"""
    return trace([(2000, V, 'short'), (4000, 'F', 'long'), (130000, 'L', 'short')], 133000)

POWER = {'video': 4000, 'wake': 130000}

def robust(V='L'):
    """O8: walk through every photo and both videos on a damaged card, then prove input still works"""
    g = [(2000, 'F', 'long')]
    g += [(4000 + 1200 * k, 'L', 'short') for k in range(7)]
    g += [(14000, 'B', 'long'), (16000, V, 'short'), (18000, 'F', 'long'),
          (33000, 'L', 'short'), (35000, 'R', 'short'), (37000, 'B', 'long'), (39000, 'L', 'short')]
    return trace(g, 41000)

ROBUST = {'back': 37000, 'probe': 39000}

def probe():
    """menu only: three tilts left, to learn the card order (CR: which way the third card lies)"""
    return trace([(2000, 'L', 'short'), (4000, 'L', 'short'), (6000, 'L', 'short')], 8000)

def slides(n_left, V='L'):
    """O11: reach the slide card with n_left tilts left from the album card, enter, watch, switch, return"""
    g = [(2000 + 2000 * k, 'L', 'short') for k in range(n_left)]
    t = 2000 + 2000 * n_left
    g += [(t, 'F', 'long'),                                        # enter slides
          (t + 23000, 'L', 'short'), (t + 25000, 'R', 'short'),   # manual switching after 22 s of auto-play
          (t + 28000, 'B', 'long')]
    return trace(g, t + 31000), {'enter': t, 'sl_L': t + 23000, 'sl_R': t + 25000, 'back': t + 28000}

if __name__ == '__main__':
    import os, sys
    d = sys.argv[1] if len(sys.argv) > 1 else os.path.join(os.path.dirname(os.path.abspath(__file__)), 'scenarios')
    os.makedirs(d, exist_ok=True)
    for name, text in (('nav', nav()), ('power', power()), ('robust', robust()), ('probe', probe())):
        open(os.path.join(d, name + '.csv'), 'w', newline='\n').write(text)
    print('scenarios written to', d)
