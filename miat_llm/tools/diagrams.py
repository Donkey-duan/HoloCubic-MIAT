"""Draw the MIAT design figures (physical architecture, IDEF0, GRAFCET) as PNG.
usage: python diagrams.py <out_dir>
All figures are generated from the specifications in this file, so they stay
consistent with core/grafcet.c and vhdl/*.vhd (same step numbers and conditions).
"""
import os, sys
import matplotlib
matplotlib.use('Agg')
import matplotlib.pyplot as plt
from matplotlib import font_manager
from matplotlib.patches import Rectangle, FancyBboxPatch, Polygon

OUT = sys.argv[1] if len(sys.argv) > 1 else '.'
os.makedirs(OUT, exist_ok=True)
# CJK face: Microsoft JhengHei on Windows (what the committed figures were drawn with),
# otherwise the Noto Sans TC copy in final_project/tools/fonts/ (see tools/make_text.py)
_HERE = os.path.dirname(os.path.abspath(__file__))
for _f, _name in [('C:/Windows/Fonts/msjh.ttc', 'Microsoft JhengHei'),
                  (os.path.join(_HERE, '..', '..', 'tools', 'fonts', 'NotoSansTC-VF.ttf'), 'Noto Sans TC')]:
    if os.path.exists(_f):
        font_manager.fontManager.addfont(_f)
        plt.rcParams['font.family'] = [_name, 'DejaVu Sans']
        break
else:
    sys.exit('no CJK font: put NotoSansTC-VF.ttf in final_project/tools/fonts/')
plt.rcParams['axes.unicode_minus'] = False

INK = '#1f2430'
MUTED = '#5b6270'
LINE = '#2b2f3a'
BOX = '#f4f6fa'
ACC = '#2563eb'
WARM = '#b45309'
GREEN = '#047857'


def new_fig(w, h, scale=0.62):
    fig = plt.figure(figsize=(w * scale, h * scale), dpi=170)
    ax = fig.add_axes([0, 0, 1, 1])
    ax.set_xlim(0, w)
    ax.set_ylim(h, 0)
    ax.axis('off')
    return fig, ax


def save(fig, name):
    fig.savefig(os.path.join(OUT, name), facecolor='white')
    plt.close(fig)
    print('wrote', name)


def arrow_head(ax, x, y, dx, dy, color=LINE, s=0.13):
    # triangle pointing in (dx, dy)
    import math
    L = math.hypot(dx, dy) or 1
    ux, uy = dx / L, dy / L
    px, py = -uy, ux
    pts = [(x, y), (x - ux * s * 1.6 + px * s * 0.6, y - uy * s * 1.6 + py * s * 0.6),
           (x - ux * s * 1.6 - px * s * 0.6, y - uy * s * 1.6 - py * s * 0.6)]
    ax.add_patch(Polygon(pts, closed=True, color=color, lw=0))


def poly(ax, pts, color=LINE, lw=1.1, head=True, ls='-'):
    xs, ys = zip(*pts)
    ax.plot(xs, ys, color=color, lw=lw, ls=ls, solid_capstyle='butt')
    if head:
        (x0, y0), (x1, y1) = pts[-2], pts[-1]
        arrow_head(ax, x1, y1, x1 - x0, y1 - y0, color)


# =============================================================== IDEF0
class Idef0:
    def __init__(self, title, node, w, h):
        self.fig, self.ax = new_fig(w, h)
        self.w, self.h = w, h
        self.boxes = {}
        self.ax.text(0.3, 0.45, title, fontsize=13, color=INK, weight='bold', va='center')
        self.ax.text(w - 0.3, h - 0.3, 'Node: %s' % node, fontsize=9, color=MUTED, ha='right', va='center')

    def box(self, key, x, y, w, h, label, num, mech_dashed=False):
        self.boxes[key] = (x, y, w, h)
        self.ax.add_patch(Rectangle((x, y), w, h, fc=BOX, ec=INK, lw=1.4))
        self.ax.text(x + w / 2, y + h / 2 - 0.08, label, ha='center', va='center', fontsize=11, color=INK, weight='bold', wrap=True)
        self.ax.text(x + w - 0.08, y + h - 0.1, num, ha='right', va='bottom', fontsize=8.5, color=MUTED)

    # side helpers: frac in 0..1 along the side
    def side(self, key, side, frac):
        x, y, w, h = self.boxes[key]
        return {'L': (x, y + h * frac), 'R': (x + w, y + h * frac),
                'T': (x + w * frac, y), 'B': (x + w * frac, y + h)}[side]

    def ext_in(self, key, frac, label, x0=0.25):
        x, y = self.side(key, 'L', frac)
        poly(self.ax, [(x0, y), (x, y)])
        self.ax.text(x0 + 0.05, y - 0.1, label, fontsize=8.5, color=INK, va='bottom')

    def ext_ctrl(self, key, frac, label, y0=0.95, dx_label=0.06):
        x, y = self.side(key, 'T', frac)
        poly(self.ax, [(x, y0), (x, y)])
        self.ax.text(x + dx_label, y0 + 0.02, label, fontsize=8.5, color=INK, va='top')

    def ext_out(self, key, frac, label, x1=None):
        x, y = self.side(key, 'R', frac)
        x1 = x1 or self.w - 0.25
        poly(self.ax, [(x, y), (x1, y)])
        self.ax.text(x1 - 0.05, y - 0.1, label, fontsize=8.5, color=INK, va='bottom', ha='right')

    def ext_mech(self, key, frac, label, y1=None, color=MUTED, dashed=False):
        x, y = self.side(key, 'B', frac)
        y1 = y1 or self.h - 0.7
        poly(self.ax, [(x, y1), (x, y)], color=color, ls='--' if dashed else '-')
        self.ax.text(x + 0.06, y1 - 0.02, label, fontsize=8, color=color, va='bottom')

    def link(self, a, afrac, b, bside, bfrac, label, via=None, lpos=None, color=LINE):
        """output of a (right side) -> input (L) or control (T) of b; via = list of
        intermediate x / y values: ('x', value) vertical lane, ('y', value) horizontal lane"""
        x0, y0 = self.side(a, 'R', afrac)
        x1, y1 = self.side(b, bside, bfrac)
        pts = [(x0, y0)]
        if via:
            cx, cy = x0, y0
            for kind, v in via:
                if kind == 'x':
                    pts.append((v, cy)); cx = v
                else:
                    pts.append((cx, v)); cy = v
            if bside == 'L':
                pts += [(cx, y1), (x1, y1)]
            else:
                pts += [(x1, cy), (x1, y1)]
        elif bside == 'L':
            xm = x1 - 0.35
            pts += [(xm, y0), (xm, y1), (x1, y1)]
        else:
            pts += [(x1, y0), (x1, y1)]
        # remove duplicate consecutive points
        clean = [pts[0]]
        for p in pts[1:]:
            if abs(p[0] - clean[-1][0]) > 1e-6 or abs(p[1] - clean[-1][1]) > 1e-6:
                clean.append(p)
        poly(self.ax, clean, color=color)
        if label:
            lx, ly = lpos if lpos else (x0 + 0.08, y0 - 0.1)
            self.ax.text(lx, ly, label, fontsize=8.5, color=color, va='bottom')

    def save(self, name):
        save(self.fig, name)


def idef0_context():
    d = Idef0('A-0  情境圖：立方懸浮顯示器（HoloCubic）多功能應用', 'A-0', 16, 9.2)
    d.box('A0', 3.9, 3.3, 8.2, 2.6, '執行立方顯示器\n多功能應用', 'A0')
    d.ext_in('A0', 0.25, '加速度原始資料 (IMU)')
    d.ext_in('A0', 0.5, '影像檔 (JPEG, /image)')
    d.ext_in('A0', 0.75, '影片檔 (MJPEG, /movie)')
    d.ext_ctrl('A0', 0.2, '系統設定\n(背光、省電)', y0=1.2)
    d.ext_ctrl('A0', 0.5, 'App 設定\n(換圖間隔、自動切換)', y0=1.2)
    d.ext_ctrl('A0', 0.8, '手勢門檻\n(傾斜、長按)', y0=1.2)
    d.ext_out('A0', 0.25, 'LCD 畫面 (RGB565 240×240)')
    d.ext_out('A0', 0.5, '背光 PWM')
    d.ext_out('A0', 0.75, 'CPU 頻率設定 / 狀態日誌')
    d.ext_mech('A0', 0.08, 'ESP32-S3\n(Arduino)', y1=8.4)
    d.ext_mech('A0', 0.28, 'IMU（QMI8658\n/ MPU6050）', y1=8.4)
    d.ext_mech('A0', 0.5, 'ST7789 LCD\n+ 分光稜鏡', y1=8.4)
    d.ext_mech('A0', 0.68, 'microSD', y1=8.4)
    d.ext_mech('A0', 0.84, 'TJpgDec / 像素\n管線加速器', y1=8.4)
    d.ax.text(0.3, 8.9, '目的：以 MIAT 方法逆向重構 HoloCubic_AIO 的相簿、影片與 JPEG 解碼功能。觀點：韌體設計者。', fontsize=8.5, color=MUTED)
    d.save('idef0_a-0.png')


def idef0_a0():
    d = Idef0('A0  執行立方顯示器多功能應用（第一層分解）', 'A0', 26, 14.2)
    W, H = 3.2, 1.7
    pos = {'A1': (1.6, 1.9), 'A2': (5.9, 3.9), 'A3': (10.2, 5.9), 'A4': (14.5, 7.9), 'A5': (19.9, 9.9)}
    names = {'A1': '偵測手勢動作', 'A2': '管理應用程式', 'A3': '播放相簿', 'A4': '播放影片', 'A5': '解碼 JPEG 影像'}
    for k, (x, y) in pos.items():
        d.box(k, x, y, W, H, names[k], k)
    # external inputs
    d.ext_in('A1', 0.5, '加速度原始資料')
    d.ext_in('A3', 0.55, '影像檔 (JPEG)')
    d.ext_in('A4', 0.55, '影片檔 (MJPEG)')
    # external controls (stubs)
    d.ext_ctrl('A1', 0.5, '手勢門檻', y0=1.0)
    d.ext_ctrl('A2', 0.82, '系統設定', y0=1.0)
    d.ext_ctrl('A3', 0.85, '相簿設定（換圖間隔）', y0=1.0)
    d.ext_ctrl('A4', 0.85, '影片設定（切換、省電）', y0=1.0)
    # gesture fork A1 -> A2, A3, A4 (controls)
    d.link('A1', 0.3, 'A2', 'T', 0.25, '手勢事件', lpos=(4.9, 2.25))
    d.link('A1', 0.3, 'A3', 'T', 0.15, None)
    d.link('A1', 0.3, 'A4', 'T', 0.12, None)
    # A2 -> A3, A4 (mode)
    d.link('A2', 0.25, 'A3', 'T', 0.4, '執行模式、App 選擇', lpos=(9.2, 4.12))
    d.link('A2', 0.25, 'A4', 'T', 0.35, None)
    # images to A5
    d.link('A2', 0.55, 'A5', 'L', 0.2, '選單影像 (JPEG)', via=[('x', 18.8)], lpos=(9.2, 4.62))
    d.link('A3', 0.4, 'A5', 'L', 0.45, 'JPEG 影像', via=[('x', 19.1)], lpos=(13.5, 6.4))
    d.link('A4', 0.35, 'A5', 'L', 0.7, 'JPEG 幀', via=[('x', 19.4)], lpos=(17.78, 8.35))
    # outputs
    d.ext_out('A2', 0.85, '背光 PWM')
    d.ext_out('A4', 0.75, 'CPU 頻率設定')
    d.ext_out('A5', 0.5, 'LCD 畫面 (RGB565)')
    # mechanisms (stubs)
    d.ext_mech('A1', 0.5, 'IMU 驅動 (I2C)', y1=4.6)
    d.ext_mech('A2', 0.5, 'ESP32-S3', y1=6.6)
    d.ext_mech('A3', 0.5, 'SD 卡', y1=8.6)
    d.ext_mech('A4', 0.5, 'SD 卡', y1=10.6)
    d.ext_mech('A5', 0.3, 'TJpgDec (軟體)', y1=12.6)
    d.ext_mech('A5', 0.75, '像素管線加速器\n(VHDL，硬體候選)', y1=12.6, color=WARM, dashed=True)
    d.ax.text(0.3, 13.75, '控制箭頭：手勢事件由 A1 分歧送到 A2～A4；執行模式由 A2 送到 A3、A4。三個影像來源（選單、相簿、影片）匯入 A5 解碼後輸出到 LCD。',
              fontsize=8.5, color=MUTED)
    d.save('idef0_a0.png')

def idef0_chain(title, node, boxes, ins, ctrls, outs, mechs, links, name, w=20, h=10.5):
    d = Idef0(title, node, w, h)
    for b in boxes:
        d.box(*b)
    for i in ins:
        d.ext_in(*i)
    for c in ctrls:
        d.ext_ctrl(*c)
    for o in outs:
        d.ext_out(*o)
    for m in mechs:
        d.ext_mech(*m)
    for l in links:
        d.link(*l[:5], **(l[5] if len(l) > 5 else {}))
    d.save(name)


def idef0_level2():
    W, H = 3.6, 1.6
    idef0_chain('A1  偵測手勢動作', 'A1',
                [('A11', 2.0, 2.2, W, H, '讀取姿態資料', 'A11'), ('A12', 7.6, 4.4, W, H, '分類瞬時動作', 'A12'),
                 ('A13', 13.2, 6.6, W, H, '判別長按動作', 'A13')],
                [('A11', 0.5, '加速度原始資料')],
                [('A11', 0.3, '取樣週期 200 ms', 1.2), ('A11', 0.75, '安裝方向 mpu_order', 1.8),
                 ('A12', 0.5, '傾斜門檻 ±4000 / ±5000 / ±1000', 1.2), ('A13', 0.5, '長按：連續 3 筆相同', 1.2)],
                [('A13', 0.5, '手勢事件 g_act')],
                [('A11', 0.5, 'IMU 驅動 (I2C)', 9.6), ('A12', 0.5, 'ESP32-S3', 9.6), ('A13', 0.5, 'ESP32-S3', 9.6)],
                [('A11', 0.5, 'A12', 'L', 0.5, {'label': '姿態樣本 (ax, ay, az)'}),
                 ('A12', 0.5, 'A13', 'L', 0.5, {'label': '瞬時動作 g_inst'})],
                'idef0_a1.png')
    idef0_chain('A2  管理應用程式', 'A2',
                [('A21', 2.0, 2.4, W, H, '選單導覽', 'A21'), ('A22', 7.6, 4.6, W, H, '啟動應用程式', 'A22'),
                 ('A23', 13.2, 6.8, W, H, '結束應用程式', 'A23')],
                [('A21', 0.5, '選單卡片 (JPEG)'), ('A23', 0.5, '開啟中的影片檔')],
                [('A21', 0.5, '手勢：左 / 右傾', 1.2), ('A22', 0.7, '手勢：前傾長按 GO_FORWARD', 1.2),
                 ('A23', 0.5, '手勢：後傾長按 RETURN、離開請求', 1.2), ('A23', 0.85, '系統設定', 1.9)],
                [('A21', 0.75, '選單影像、解碼請求', 13.0), ('A22', 0.75, '執行模式=APP、檔案清單', 18.4),
                 ('A23', 0.5, '執行模式=MENU、選單影像、CPU 頻率還原')],
                [('A21', 0.5, 'ESP32-S3', 9.8), ('A22', 0.5, '儲存裝置 (SD / 內嵌)', 9.8), ('A23', 0.5, 'ESP32-S3', 9.8)],
                [('A21', 0.35, 'A22', 'T', 0.3, {'label': '目前 App g_app'})],
                'idef0_a2.png', h=10.8)
    idef0_chain('A3  播放相簿', 'A3',
                [('A31', 2.0, 2.4, W, H, '判斷換圖', 'A31'), ('A32', 7.6, 4.6, W, H, '選擇下一張影像', 'A32'),
                 ('A33', 13.2, 6.8, W, H, '載入影像檔', 'A33')],
                [('A32', 0.6, '檔案清單 (/image)'), ('A33', 0.75, '影像檔 (JPEG)')],
                [('A31', 0.3, '手勢：左 / 右傾', 1.2), ('A31', 0.75, '換圖間隔 (預設 10 s，展示 3 s)', 1.8)],
                [('A33', 0.4, 'JPEG 影像、解碼請求')],
                [('A31', 0.5, '系統時脈 hal_millis', 9.8), ('A33', 0.5, 'SD 卡驅動 / 內嵌檔案', 9.8)],
                [('A31', 0.5, 'A32', 'T', 0.4, {'label': '換圖請求、方向'}),
                 ('A32', 0.5, 'A33', 'L', 0.35, {'label': '影像路徑'})],
                'idef0_a3.png', h=10.8)
    W4 = 3.3
    idef0_chain('A4  播放影片', 'A4',
                [('A41', 1.6, 2.4, W4, H, '處理影片手勢', 'A41'), ('A42', 6.0, 4.5, W4, H, '開啟影片檔', 'A42'),
                 ('A43', 10.4, 6.6, W4, H, '擷取 JPEG 幀', 'A43'), ('A44', 14.8, 8.7, W4, H, '調整 CPU 頻率', 'A44')],
                [('A42', 0.6, '影片檔 (MJPEG)')],
                [('A41', 0.5, '手勢：左 / 右傾', 1.2), ('A42', 0.75, '自動切換 switch_flag', 1.2),
                 ('A44', 0.75, '省電設定 power_flag', 1.2)],
                [('A43', 0.35, 'JPEG 幀、解碼請求'), ('A44', 0.5, 'CPU 頻率 240/160/80 MHz')],
                [('A42', 0.5, 'SD 卡驅動', 12.0), ('A43', 0.5, '串流緩衝 20 KB', 12.0)],
                [('A41', 0.4, 'A42', 'T', 0.35, {'label': '開檔請求、方向'}),
                 ('A41', 0.75, 'A44', 'T', 0.35, {'label': '最後操作時間', 'lpos': (5.2, 3.45)}),
                 ('A42', 0.5, 'A43', 'L', 0.4, {'label': '影片串流 (EACH_READ 2500 B)'}),
                 ('A43', 0.75, 'A42', 'T', 0.15, {'label': '檔尾 EOF', 'via': [('x', 14.2), ('y', 3.9)], 'lpos': (13.75, 7.65)})],
                'idef0_a4.png', w=21, h=12.6)
    W5, H5 = 3.0, 1.5
    idef0_chain('A5  解碼 JPEG 影像（虛線＝硬體加速候選）', 'A5',
                [('A51', 1.4, 2.2, W5, H5, '解析檔頭', 'A51'), ('A52', 5.4, 4.0, W5, H5, '熵解碼與反量化', 'A52'),
                 ('A53', 9.4, 5.8, W5, H5, '反離散餘弦轉換', 'A53'), ('A54', 13.4, 7.6, W5, H5, '色彩空間轉換', 'A54'),
                 ('A55', 17.4, 9.4, W5, H5, '輸出像素區塊', 'A55')],
                [('A51', 0.5, 'JPEG 位元流')],
                [('A51', 0.5, '縮放 scale=0', 1.2)],
                [('A55', 0.5, 'LCD 畫面')],
                [('A51', 0.5, 'ESP32-S3', 12.4), ('A52', 0.5, 'ESP32-S3 (位元序列)', 12.4),
                 ('A53', 0.5, '像素管線 G531', 12.4, WARM, True), ('A54', 0.5, '像素管線 G533', 12.4, WARM, True),
                 ('A55', 0.5, 'ST7789 SPI 驅動', 12.4)],
                [('A51', 0.3, 'A52', 'T', 0.4, {'label': '霍夫曼表、量化表、尺寸'}),
                 ('A51', 0.7, 'A52', 'L', 0.5, {'label': '熵編碼資料', 'lpos': (4.5, 3.2)}),
                 ('A52', 0.5, 'A53', 'L', 0.5, {'label': 'DCT 係數 6×64 (int32)'}),
                 ('A53', 0.5, 'A54', 'L', 0.5, {'label': 'YCbCr 樣本 384 (int16)'}),
                 ('A54', 0.5, 'A55', 'L', 0.5, {'label': 'RGB565 MCU 16×16'}),
                 ('A55', 0.25, 'A52', 'T', 0.75, {'label': '下一個 MCU 位置', 'via': [('x', 20.9), ('y', 3.5)], 'lpos': (17.0, 3.25)})],
                'idef0_a5.png', w=22, h=13.2)


# ============================================================ GRAFCET
class Grafcet:
    S = 0.56  # step size

    def __init__(self, title, w, h, scale=0.62):
        self.fig, self.ax = new_fig(w, h, scale)
        self.steps = {}
        self.pending = []
        self.ax.text(0.3, 0.4, title, fontsize=12, color=INK, weight='bold', va='center')

    def trans(self, *a, **k):          # drawn at save(), after all steps exist
        self.pending.append((a, k))

    def step(self, sid, x, y, action=None, initial=False, sub=False, aw=None, color=INK):
        s = self.S
        self.steps[sid] = (x, y)
        ax = self.ax
        ax.add_patch(Rectangle((x - s / 2, y - s / 2), s, s, fc='white', ec=color, lw=1.3))
        if initial:
            ax.add_patch(Rectangle((x - s / 2 + 0.06, y - s / 2 + 0.06), s - 0.12, s - 0.12, fc='none', ec=color, lw=1.0))
        ax.text(x, y, str(sid), ha='center', va='center', fontsize=9 if len(str(sid)) < 4 else 7.5, color=color, weight='bold')
        if action:
            lines = action.split('\n')
            aw = aw or max(1.2, 0.165 * max(len(l) for l in lines) + 0.3)
            ah = 0.34 + 0.26 * (len(lines) - 1)
            x0 = x + s / 2 + 0.25
            ax.plot([x + s / 2, x0], [y, y], color=LINE, lw=1.0)
            ax.add_patch(Rectangle((x0, y - ah / 2), aw, ah, fc=BOX if not sub else '#fff7ed', ec=LINE, lw=1.0))
            if sub:
                ax.add_patch(Rectangle((x0 + 0.06, y - ah / 2), aw - 0.12, ah, fc='none', ec=LINE, lw=0.8))
            ax.text(x0 + 0.12 + (0.06 if sub else 0), y, action, ha='left', va='center', fontsize=8, color=INK, linespacing=1.25)

    def _trans(self, src, dst, x, y, cond, lane=None, drop=0.28, and_div=False, and_conv=False, up_level=None, cx=None):
        ax, s = self.ax, self.S
        if isinstance(src, (int, str)):
            src = [src]
        if isinstance(dst, (int, str)):
            dst = [dst]
        # --- sources -> bar
        if and_conv:
            yl = y - 0.3
            xs = [self.steps[k][0] for k in src] + [x]
            ax.plot([min(xs) - 0.15, max(xs) + 0.15], [yl - 0.035, yl - 0.035], color=LINE, lw=1.0)
            ax.plot([min(xs) - 0.15, max(xs) + 0.15], [yl + 0.035, yl + 0.035], color=LINE, lw=1.0)
            for k in src:
                sx, sy = self.steps[k]
                ax.plot([sx, sx], [sy + s / 2, yl - 0.035], color=LINE, lw=1.0)
            ax.plot([x, x], [yl + 0.035, y], color=LINE, lw=1.0)
        else:
            for k in src:
                sx, sy = self.steps[k]
                if abs(sx - x) < 1e-6:
                    ax.plot([sx, sx], [sy + s / 2, y], color=LINE, lw=1.0)
                else:
                    yd = sy + s / 2 + 0.2
                    ax.plot([sx, sx, x, x], [sy + s / 2, yd, yd, y], color=LINE, lw=1.0)
        # --- bar and condition
        ax.plot([x - 0.2, x + 0.2], [y, y], color=INK, lw=2.4)
        ax.text((cx if cx is not None else x + 0.28), y, cond, ha='left', va='center', fontsize=8, color=ACC)
        # --- bar -> targets
        if and_div and all(self.steps[k][1] < y for k in dst):
            # AND divergence of a loop-back transition: own double bar above the targets
            yc = up_level
            xs = [self.steps[k][0] for k in dst]
            ax.plot([x, x, lane, lane, min(xs) - 0.15], [y, y + drop, y + drop, yc, yc], color=LINE, lw=1.0)
            arrow_head(ax, lane, (y + drop + yc) / 2 - 0.1, 0, -1)
            for dd in (-0.035, 0.035):
                ax.plot([min(xs) - 0.15, max(xs) + 0.15], [yc + dd, yc + dd], color=LINE, lw=1.0)
            for k in dst:
                dx, dy = self.steps[k]
                ax.plot([dx, dx], [yc + 0.035, dy - s / 2], color=LINE, lw=1.0)
            return
        if and_div:
            yl = y + 0.3
            xs = [self.steps[k][0] for k in dst] + [x]
            ax.plot([x, x], [y, yl - 0.035], color=LINE, lw=1.0)
            ax.plot([min(xs) - 0.15, max(xs) + 0.15], [yl - 0.035, yl - 0.035], color=LINE, lw=1.0)
            ax.plot([min(xs) - 0.15, max(xs) + 0.15], [yl + 0.035, yl + 0.035], color=LINE, lw=1.0)
            for k in dst:
                dx, dy = self.steps[k]
                ax.plot([dx, dx], [yl + 0.035, dy - s / 2], color=LINE, lw=1.0)
            return
        for k in dst:
            dx, dy = self.steps[k]
            if dy > y:
                if abs(dx - x) < 1e-6:
                    ax.plot([x, x], [y, dy - s / 2], color=LINE, lw=1.0)
                else:
                    yc = dy - s / 2 - 0.2
                    ax.plot([x, x, dx, dx], [y, yc, yc, dy - s / 2], color=LINE, lw=1.0)
            else:   # loop back through a lane
                yc = up_level if up_level is not None else dy - s / 2 - 0.2
                pts = [(x, y), (x, y + drop), (lane, y + drop), (lane, yc), (dx, yc), (dx, dy - s / 2)]
                xs, ys = zip(*pts)
                ax.plot(xs, ys, color=LINE, lw=1.0)
                arrow_head(ax, lane, (y + drop + yc) / 2 - 0.1, 0, -1)

    def note(self, x, y, text, color=MUTED, size=8):
        self.ax.text(x, y, text, fontsize=size, color=color, va='top', linespacing=1.3)

    def save(self, name):
        for a, k in self.pending:
            self._trans(*a, **k)
        save(self.fig, name)


def g0():
    g = Grafcet('GRAFCET0  主控制器（A0）', 16.5, 12.0)
    m = 4.0
    g.step(0, m, 1.2, 'sysInit()：載入設定、背光、CPU 頻率', initial=True)
    g.step(6, 13.0, 2.9, 'safeStop()：關背光')
    g.trans(0, 1, m, 2.05, 'init_ok')
    g.trans(0, 6, 13.0, 2.05, 'init_fail')
    g.step(1, m, 2.9, 'G1  偵測手勢動作', sub=True)
    g.trans(1, 2, m, 3.75, 'X15')
    g.step(2, m, 4.6, 'G2  管理應用程式', sub=True)
    g.trans(2, 1, 2.6, 5.6, 'X24·menu·/dreq', lane=0.45, drop=0.3, cx=0.85)
    g.trans(2, 3, m, 5.6, 'X24·app·pic')
    g.trans(2, 4, 8.5, 5.6, 'X24·app·media')
    g.trans(2, 5, 13.0, 5.6, 'X24·menu·dreq')
    g.step(3, m, 6.8, 'G3  播放相簿', sub=True)
    g.step(4, 8.5, 6.8, 'G4  播放影片', sub=True)
    g.trans(3, 1, 3.4, 7.9, 'X34·/dreq', lane=0.45, drop=0.32, cx=2.15)
    g.trans(3, 5, 4.6, 7.9, 'X34·dreq')
    g.trans(4, 1, 7.9, 7.9, 'X45·/dreq', lane=0.45, drop=0.32, cx=6.65)
    g.trans(4, 5, 9.1, 7.9, 'X45·dreq')
    g.step(5, 13.0, 9.5, 'G5  解碼 JPEG 影像', sub=True)
    g.trans(5, 1, 13.0, 10.45, 'X56', lane=0.45, drop=0.3)
    g.note(0.3, 11.3, 'dreq = decode_req（有影像待解碼）。條件於 grafcet0() 開頭由 sampleInputs() 取樣成快照 c；'
                      'X15、X24、X34、X45、X56 為子 GRAFCET 結束步，\n父轉移同時清除子結束步並復位子初始步（例：x1=0; x15=0; x10=1; x2=1）。'
                      '回到步驟 1 的各分支以左側單線匯聚（OR 匯聚）。')
    g.save('grafcet_g0.png')

def g1():
    g = Grafcet('GRAFCET1  偵測手勢動作（A1）', 11.5, 10.6)
    g.step(10, 2.5, 1.2, None, initial=True)
    g.trans(10, 11, 2.5, 2.0, 'X1')
    g.step(11, 2.5, 2.8, 'clearAction()：g_act = UNKNOWN')
    g.trans(11, 12, 2.5, 3.65, 'tick（距上次取樣 ≥ 200 ms）')
    g.trans(11, 15, 8.6, 3.65, '/tick')
    g.step(12, 2.5, 4.5, 'readImu()：A11 讀取並轉換軸向')
    g.trans(12, 13, 2.5, 5.35, 'imu_ok')
    g.trans(12, 15, 7.6, 5.35, '/imu_ok')
    g.step(13, 2.5, 6.2, 'classifyAction()：A12 門檻分類')
    g.trans(13, 14, 2.5, 7.0, '=1')
    g.step(14, 2.5, 7.8, 'detectLongPress()：A13 長按判別')
    g.trans(14, 15, 2.5, 8.6, '=1')
    g.step(15, 2.5, 9.4, '結束步（由 G0 復位）', aw=2.9)
    g.trans(15, 10, 1.6, 10.15, '=1', lane=0.6, drop=0.2, cx=1.85)
    g.save('grafcet_g1.png')


def g2():
    g = Grafcet('GRAFCET2  管理應用程式（A2）', 14.2, 7.6)
    g.step(20, 5.5, 1.2, None, initial=True)
    g.trans(20, 21, 1.6, 2.15, 'X2·menu·/go')
    g.trans(20, 22, 4.6, 2.15, 'X2·menu·go')
    g.trans(20, 23, 7.6, 2.15, 'X2·app·leave')
    g.trans(20, 24, 10.6, 2.15, 'X2·app·/leave')
    g.step(21, 1.6, 3.1, 'navigateMenu()', aw=1.9)
    g.step(22, 4.6, 3.1, 'appEnter()', aw=1.5)
    g.step(23, 7.6, 3.1, 'appExit()', aw=1.4)
    g.trans(21, 24, 1.6, 4.05, '=1')
    g.trans(22, 24, 4.6, 4.05, '=1')
    g.trans(23, 24, 7.6, 4.05, '=1')
    g.step(24, 10.6, 5.2, '結束步（由 G0 復位）', aw=2.9)
    g.trans(24, 20, 10.6, 6.1, '=1', lane=13.6, drop=0.25)
    g.note(0.3, 6.8, 'go = (g_act == GO_FORWARD)；leave = (g_act == RETURN) 或 App 要求離開 (f_quit)。'
                     '左右傾改變 g_app 時 navigateMenu() 設定 decode_req 並指定選單卡片。')
    g.save('grafcet_g2.png')


def g3():
    g = Grafcet('GRAFCET3  播放相簿（A3）', 11.8, 9.0)
    g.step(30, 2.5, 1.2, None, initial=True)
    g.trans(30, 31, 2.5, 2.0, 'X3')
    g.step(31, 2.5, 2.8, 'checkSwitch()：A31 手勢或計時換圖')
    g.trans(31, 32, 2.5, 3.65, 'refresh')
    g.trans(31, 34, 8.8, 3.65, '/refresh')
    g.step(32, 2.5, 4.5, 'selectNextImage()：A32')
    g.trans(32, 33, 2.5, 5.3, '=1')
    g.step(33, 2.5, 6.1, 'loadImage()：A33，成功則 decode_req=1')
    g.trans(33, 34, 2.5, 6.9, '=1')
    g.step(34, 8.8, 7.8, '結束步', aw=1.2)
    g.trans(34, 30, 8.8, 8.45, '=1', lane=11.2, drop=0.15)
    g.save('grafcet_g3.png')


def g4():
    g = Grafcet('GRAFCET4  播放影片（A4）', 13.4, 11.7)
    g.step(40, 2.5, 1.2, None, initial=True)
    g.trans(40, 41, 2.5, 2.0, 'X4')
    g.step(41, 2.5, 2.8, 'handleVideoGesture()：A41')
    g.trans(41, 42, 2.5, 3.65, 'need_open')
    g.trans(41, 43, 6.2, 3.65, '/need_open')
    g.step(42, 2.5, 4.6, 'openVideo()：A42')
    g.trans(42, 43, 2.5, 5.45, 'vid_ok')
    g.trans(42, 45, 10.2, 5.45, '/vid_ok（離開）')
    g.step(43, 2.5, 6.4, 'extractFrame()：A43\n每掃描讀 2500 B，找 FFD9')
    g.trans(43, 46, 2.5, 7.35, 'frame_ready')
    g.trans(43, 42, 6.8, 7.35, '/frame_ready·eof', lane=8.9, drop=0.25, up_level=3.95)
    g.step(46, 2.5, 8.2, 'frameDue()：A46\n這一幀到播放時間了沒（P5，12/18）')
    g.trans(46, 45, 2.5, 9.0, 'due（decode_req=1）')
    g.trans(46, 43, 1.0, 9.0, 'late（丟幀）', lane=0.45, drop=0.25, up_level=5.9)
    g.step(45, 10.2, 10.0, '結束步', aw=1.2)
    g.trans(45, 40, 10.2, 10.6, '=1', lane=12.9, drop=0.15)
    g.note(0.3, 11.0, '43 的其餘情況（幀未完整且未到檔尾）沒有成立的轉移：停留在 43，下個掃描繼續讀取（GRAFCET 等待語義）。', size=7.5)
    g.note(0.3, 11.35, '46 太早也一樣停留：等到該幀的播放時間才解碼；太晚就把這幀讀掉不解碼。原本 44 的 adjustCpuFreq() 移到 G6 時脈服務。', size=7.5)
    g.save('grafcet_g4.png')


def g6():
    g = Grafcet('GRAFCET6  時脈服務（CPU 頻率的唯一擁有者，P5）', 12.6, 5.6)
    g.step(60, 2.5, 1.2, None, initial=True)
    g.trans(60, 61, 2.5, 2.0, 'clk_due（每 100 ms）')
    g.step(61, 2.5, 2.9, 'chooseCpuFreq()：A61\n依每幀剩餘時間與晶片溫度')
    g.trans(61, 60, 2.5, 3.8, '=1', lane=10.6, drop=0.15)
    g.note(0.3, 4.75, '原版把調頻放在影片迴圈裡（A44），閒置 90 s／120 s 就降到 160／80 MHz，影片跟著變慢。', size=7.5)
    g.note(0.3, 5.1, '這裡改成只有這個服務動 CPU 頻率：影片在播時看每幀剩餘時間，沒在播才看閒置時間，晶片過熱一律降。', size=7.5)
    g.save('grafcet_g6.png')


def g5():
    g = Grafcet('GRAFCET5  解碼 JPEG 影像（A5，軟體版）', 12.2, 11.4)
    g.step(50, 2.5, 1.2, None, initial=True)
    g.trans(50, 51, 2.5, 2.0, 'X5')
    g.step(51, 2.5, 2.8, 'parseHeader()：A51 jd_prepare')
    g.trans(51, 52, 2.5, 3.65, 'hdr_ok')
    g.trans(51, 56, 9.6, 3.65, '/hdr_ok')
    g.step(52, 2.5, 4.5, 'entropyDecode()：A52 一個 MCU')
    g.trans(52, 53, 2.5, 5.3, 'ent_ok')
    g.trans(52, 56, 8.6, 5.3, '/ent_ok')
    g.step(53, 2.5, 6.1, 'inverseDct()：A53')
    g.trans(53, 54, 2.5, 6.85, '=1')
    g.step(54, 2.5, 7.6, 'colorConvert()：A54')
    g.trans(54, 55, 2.5, 8.35, '=1')
    g.step(55, 2.5, 9.1, 'pushBlock()：A55 送 LCD、下一 MCU', aw=3.9)
    g.trans(55, 52, 0.95, 9.75, 'mcu_left', lane=0.4, drop=0.0, up_level=3.95, cx=1.15)
    g.trans(55, 56, 7.6, 9.75 - 0.0, '/mcu_left', cx=7.85)
    g.step(56, 9.6, 10.6, '結束步', aw=1.2)
    g.trans(56, 50, 9.6, 11.15, '=1', lane=11.7, drop=0.1)
    g.save('grafcet_g5.png')


def g5hw():
    g = Grafcet("GRAFCET5'  解碼 JPEG 影像（A5，軟硬體協同版，HW_ACCEL）", 14.6, 11.4)
    g.step(50, 3.5, 1.2, None, initial=True)
    g.trans(50, 51, 3.5, 2.0, 'X5')
    g.step(51, 3.5, 2.8, 'parseHeader()：A51（限 4:2:0）')
    g.trans(51, 52, 3.5, 3.65, 'hdr_ok')
    g.trans(51, 58, 12.8, 3.65, '/hdr_ok')
    g.step(52, 3.5, 4.5, 'entropyDecode()：第一個 MCU')
    g.trans(52, [53, 54], 3.5, 5.3, 'ent_ok', and_div=True)
    g.trans(52, 58, 11.6, 5.3, '/ent_ok')
    g.step(53, 1.6, 6.4, '硬體：START→G53\n(A53+A54 MCU k)', aw=2.2, sub=True)
    g.step(54, 5.8, 6.4, '軟體：entropyPrefetch()\n(A52 MCU k+1)', aw=2.6)
    g.trans([53, 54], 55, 3.5, 7.55, 'hw_done·pref_done', and_conv=True)
    g.step(55, 3.5, 8.4, 'pushBlockHw()：讀 PIX RAM、/START', aw=3.9)
    g.trans(55, [53, 54], 0.75, 9.25, 'mcu_left·pref_ok', lane=0.3, drop=0.0, up_level=5.9, cx=0.95, and_div=True)
    g.trans(55, 58, 8.2, 9.25, '/mcu_left + /pref_ok')
    g.step(58, 11.6, 10.4, '結束步', aw=1.2)
    g.trans(58, 50, 11.6, 10.95, '=1', lane=14.1, drop=0.1)
    g.note(0.3, 11.05, '53 與 54 同時活躍：加速器處理 MCU k 時，CPU 解碼 MCU k+1（AND 分歧／匯聚，獨立 if）。', size=7.5)
    g.save('grafcet_g5hw.png')


def g53():
    g = Grafcet('GRAFCET53 / 531 / 533  像素重建加速器（VHDL，硬體 START/FINISH 形式）', 25.0, 10.4)
    y0 = 0.5
    g.step(530, 2.5, 1.7, 'b <= 0；匯流排寫入係數', initial=True)
    g.trans(530, 531, 2.5, 2.55, 'START')
    g.step(531, 2.5, 3.4, 'G531：區塊 b 的 IDCT / DC', sub=True)
    g.trans(531, 532, 2.5, 4.25, 'X5313')
    g.step(532, 2.5, 5.1, 'yuv(b) <= 輸出；b <= b+1')
    g.trans(532, 533, 2.5, 5.95, 'b = 5')
    g.trans(532, 531, 4.6, 5.95, 'b ≠ 5', lane=7.4, drop=0.25, up_level=2.92)
    g.step(533, 2.5, 6.8, 'G533：色彩管線', sub=True)
    g.trans(533, 534, 2.5, 7.65, 'X5332')
    g.step(534, 2.5, 8.5, 'FINISH')
    g.trans(534, 530, 2.5, 9.3, '/START', lane=0.5, drop=0.25, up_level=1.22)
    o = 8.6
    g.ax.text(o, 1.0, 'G531  IDCT 引擎（pp_idct.vhd）', fontsize=10, color=GREEN, weight='bold', va='center')
    g.step(5310, o + 1.2, 1.9, 'tmp <= 係數(b)', initial=True, color=GREEN)
    g.trans(5310, 5311, o + 1.2, 2.75, 'X531·IDCT')
    g.trans(5310, 5314, o + 6.0, 2.75, 'X531·DC')
    g.step(5311, o + 1.2, 3.6, '行 IDCT：第 ci 行\n(8 clk)', color=GREEN)
    g.trans(5311, 5312, o + 1.2, 4.45, 'ci = 7')
    g.step(5312, o + 1.2, 5.3, '列 IDCT：第 ri 列、>>8\n(8 clk)', color=GREEN)
    g.trans(5312, 5313, o + 1.2, 6.15, 'ri = 7')
    g.step(5314, o + 6.0, 3.6, 'DC 填值\n(c0/256)+128', color=GREEN, aw=2.0)
    g.trans(5314, 5313, o + 6.0, 4.45, '=1')
    g.step(5313, o + 1.2, 7.0, 'FINISH', color=GREEN)
    g.trans(5313, 5310, o + 1.2, 7.8, '/START（X531=0）', lane=o + 0.25, drop=0.25, up_level=1.42)
    p = 18.4
    g.ax.text(p - 0.2, 1.0, 'G533  色彩管線（pp_color.vhd）', fontsize=10, color=WARM, weight='bold', va='center')
    g.step(5330, p + 0.6, 1.9, 'p <= 0', initial=True, color=WARM)
    g.trans(5330, 5331, p + 0.6, 2.75, 'X533')
    g.step(5331, p + 0.6, 3.6, '3 級管線，每 clk 1 像素\nS1 取樣→S2 乘法→S3 截斷打包', color=WARM, aw=4.6)
    g.trans(5331, 5332, p + 0.6, 4.45, 'v2·(a2 = 255)')
    g.step(5332, p + 0.6, 5.3, 'FINISH', color=WARM)
    g.trans(5332, 5330, p + 0.6, 6.1, '/START（X533=0）', lane=p - 0.15, drop=0.25, up_level=1.42)
    g.note(8.6, 9.0, '延遲（GHDL 量測）＝ 262 + 4×DC 區塊 + 19×IDCT 區塊 clocks；每個 MCU 286～376 clocks。\n'
                     '子 GRAFCET 的 START＝父步活躍（X531、X533）；子控制器在 /START 時自行回到初始步（硬體版握手）。', size=8)
    g.save('grafcet_g53.png')

def physical():
    fig, ax = new_fig(18.6, 10.8)
    ax.text(0.3, 0.45, '實體架構（Physical Architecture）', fontsize=13, weight='bold', color=INK, va='center')

    def blk(x, y, w, h, title, body, ec=INK, fc=BOX, dashed=False):
        ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle='round,pad=0.02,rounding_size=0.12', fc=fc, ec=ec, lw=1.4,
                                    ls='--' if dashed else '-'))
        ax.text(x + 0.2, y + 0.32, title, fontsize=10.5, weight='bold', color=ec, va='center')
        ax.text(x + 0.2, y + 0.65, body, fontsize=8.3, color=INK, va='top', linespacing=1.35)

    blk(6.5, 2.6, 5.6, 4.6, 'ESP32-S3（Waveshare ESP32-S3-LCD-1.3）',
        'Xtensa LX7 雙核 240 MHz\nSRAM 512 KB / PSRAM 8 MB / Flash 16 MB\n\n軟體分層：\n  grafcet.c   控制器 G0～G5（合成）\n  datapath.c  動作函式 A11～A55\n  tjpgd.c     JPEG 解碼（分段 API）\n  hal_esp32   HAL + 驅動', ec=ACC)
    blk(14.1, 1.2, 4.2, 2.4, 'ST7789 1.3" IPS LCD', '240×240 RGB565\nSPI 40 MHz', ec=INK)
    blk(14.1, 4.1, 4.2, 1.7, '分光稜鏡（Prism）', '光學反射形成懸浮影像\n顯示需鏡像 / 列偏移 80', ec=MUTED)
    blk(14.1, 6.4, 4.2, 1.7, 'QMI8658 六軸 IMU', 'I2C 400 kHz，位址 0x6B\n±2 g（16384 LSB/g）', ec=INK)
    blk(0.4, 2.6, 3.7, 1.8, 'microSD', 'SDMMC 1-bit\n/image  /movie  /system', ec=INK)
    blk(0.4, 5.2, 3.7, 1.8, 'USB-C（USB Serial/JTAG）', '燒錄、序列日誌、\n狀態軌跡與統計輸出', ec=INK)
    blk(6.5, 8.0, 5.6, 1.5, '像素重建加速器（設計與模擬）', 'pixpipe_top.vhd：G53 / G531 / G533\nGHDL 驗證；整合時以 C 模型代替', ec=WARM, dashed=True)

    def wire(pts, label, lx, ly, color=LINE, ha='left'):
        poly(ax, pts, color=color, head=True)
        ax.text(lx, ly, label, fontsize=7.8, color=color, ha=ha, va='center')

    wire([(12.1, 2.85), (14.1, 2.85)], '', 0, 0)
    ax.text(12.2, 2.75, 'FSPI：SCK40 MOSI41\nCS39 DC38 RST42', fontsize=7.8, color=LINE, va='bottom')
    wire([(12.1, 3.35), (14.1, 3.35)], '', 0, 0)
    ax.text(12.2, 3.45, '背光 PWM GPIO20', fontsize=7.8, color=LINE, va='top')
    wire([(16.2, 3.6), (16.2, 4.1)], '', 0, 0, color=MUTED)
    wire([(14.1, 7.2), (12.1, 6.5)], 'I2C SDA47 SCL48', 12.2, 7.3)
    wire([(6.5, 3.5), (4.1, 3.5)], 'CLK21 CMD18 D0 16', 5.3, 3.25, ha='center')
    wire([(4.1, 6.1), (6.5, 6.1)], 'USB D+/D−', 5.3, 5.85, ha='center')
    poly(ax, [(9.3, 7.2), (9.3, 8.0)], color=WARM, ls='--')
    ax.text(9.45, 7.6, '匯流排：係數 RAM / PIX RAM / START / FINISH', fontsize=7.8, color=WARM, va='center')
    ax.text(0.3, 10.05, '原版 HoloCubic：ESP32-PICO-D4 + MPU6050（SDA32/SCL33）+ ST7789（MOSI23 SCLK18 DC2 RST4 BL5）+ SD（SPI）。'
                       '重構後只需替換 HAL 與驅動，控制器與資料路徑不變。', fontsize=8, color=MUTED, va='top')
    save(fig, 'phys_arch.png')


if __name__ == '__main__':
    physical()
    idef0_context()
    idef0_a0()
    idef0_level2()
    g0(); g1(); g2(); g3(); g4(); g5(); g5hw(); g53(); g6()
