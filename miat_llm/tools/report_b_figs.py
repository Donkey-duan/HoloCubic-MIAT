"""report_b_figs.py - figures of report B (MIAT + LLM), 2026-12-27.

Uses the drawing code of diagrams.py (same step numbers and conditions as core/grafcet.c) with a face that has a
readable weight on macOS, and redraws the figures that the time base and the clock service changed:
physical architecture (the cube as it is measured), IDEF0 A0 (A6 added) and A4 (A46 added, A44 moved to A6), A6.
usage: python3 tools/report_b_figs.py <out_dir>
"""
import os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
OUT = sys.argv[1]
import diagrams as D                       # reads the out folder from argv[1]
from matplotlib import font_manager
for f in ('/System/Library/Fonts/STHeiti Medium.ttc', 'C:/Windows/Fonts/msjh.ttc'):
    if os.path.exists(f):
        font_manager.fontManager.addfont(f)
        D.plt.rcParams['font.family'] = [font_manager.FontProperties(fname=f).get_name(), 'DejaVu Sans']
        break
from matplotlib.patches import FancyBboxPatch
from matplotlib.axes import Axes
SCALE = 1.0     # letters of the two widest figures are drawn larger, because the page shrinks them most
_text = Axes.text
WORDS = {'IMU 驅動 (I2C)': '感測服務 G7', 'extractFrame()：A43\n每掃描讀 2500 B，找 FFD9': 'extractFrame()：A43\n走到下一幀的開頭', 
         'chooseCpuFreq()：A61\n依每幀剩餘時間與晶片溫度': 'chooseCpuFreq()：A61\n這部影片夠用的最低時脈，過熱就降'}     # the clock belongs to A6 now
def _bigger(self, *a, **k):
    a = tuple(WORDS.get(x, x) if isinstance(x, str) else x for x in a)
    if 'fontsize' in k: k['fontsize'] = k['fontsize'] * SCALE
    if k.get('color') == D.ACC and k.get('ha') == 'left' and a[2] != '=1': k['bbox'] = {'fc': 'white', 'ec': 'none', 'pad': 0.4}     # a line behind a condition does not cross it out
    return _text(self, *a, **k)
Axes.text = _bigger


def a0():
    d = D.Idef0('A0  執行立方顯示器多功能應用（第一層分解）', 'A0', 26, 15.6)
    W, H = 3.2, 1.7
    pos = {'A1': (2.4, 1.9), 'A2': (6.3, 3.9), 'A3': (10.2, 5.9), 'A4': (14.3, 7.9), 'A5': (19.0, 9.9), 'A6': (19.0, 12.5)}
    names = {'A1': '偵測手勢動作', 'A2': '管理應用程式', 'A3': '播放相簿', 'A4': '播放影片', 'A5': '解碼 JPEG 影像', 'A6': '管理 CPU 時脈'}
    for k, (x, y) in pos.items():
        d.box(k, x, y, W, H, names[k], k)
    d.ext_in('A1', 0.5, '加速度原始資料')
    d.ext_in('A2', 0.62, '選單卡片 (JPEG)')
    d.ext_in('A3', 0.55, '影像檔 (JPEG)')
    d.ext_in('A4', 0.55, '影片檔 (MJPEG)')
    d.ext_in('A6', 0.75, '晶片溫度')
    d.ext_ctrl('A1', 0.5, '手勢門檻', y0=1.0)
    d.ext_ctrl('A2', 0.82, '系統設定', y0=1.0)
    d.ext_ctrl('A3', 0.85, '相簿設定（換圖間隔）', y0=1.0)
    d.ext_ctrl('A4', 0.85, '影片設定（幀率、切換）', y0=1.0)
    d.link('A1', 0.3, 'A2', 'T', 0.25, '手勢事件', lpos=(5.7, 2.25))
    d.link('A1', 0.3, 'A3', 'T', 0.15, None)
    d.link('A1', 0.3, 'A4', 'T', 0.12, None)
    d.link('A2', 0.25, 'A3', 'T', 0.4, '執行模式', lpos=(9.55, 4.2))
    d.link('A2', 0.25, 'A4', 'T', 0.35, None)
    d.link('A2', 0.55, 'A5', 'L', 0.2, '選單影像', via=[('x', 18.0)], lpos=(9.55, 4.72))
    d.link('A3', 0.4, 'A5', 'L', 0.45, 'JPEG 影像', via=[('x', 18.3)], lpos=(13.5, 6.4))
    d.link('A4', 0.35, 'A5', 'L', 0.7, 'JPEG 幀', via=[('x', 18.6)], lpos=(18.66, 9.6))
    d.link('A4', 0.75, 'A6', 'L', 0.35, '每幀剩餘時間', via=[('x', 17.75)], lpos=(15.75, 13.0))
    d.link('A3', 0.12, 'A2', 'T', 0.95, '離開請求', via=[('x', 13.75), ('y', 3.35)], lpos=(12.0, 3.32))
    d.link('A4', 0.12, 'A2', 'T', 0.95, None, via=[('x', 17.6), ('y', 3.35)])
    d.ext_out('A2', 0.85, '背光 PWM')
    d.ext_out('A5', 0.5, 'LCD 畫面 (RGB565)')
    d.ext_out('A6', 0.5, 'CPU 頻率設定')
    d.ext_mech('A1', 0.5, 'IMU 驅動 (I2C)', y1=4.6)
    d.ext_mech('A2', 0.5, 'ESP32-S3', y1=6.6)
    d.ext_mech('A3', 0.5, '儲存裝置', y1=8.6)
    d.ext_mech('A4', 0.3, '儲存裝置', y1=10.6)
    d.ext_mech('A5', 0.2, 'ESP32-S3', y1=12.2)
    d.ext_mech('A5', 0.62, '像素管線加速器 (VHDL)', y1=12.2, color=D.WARM, dashed=True)
    d.ax.text(0.3, 15.2, '手勢事件由 A1 送到 A2～A4；執行模式由 A2 送到 A3、A4，離開請求回到 A2。選單、相簿、影片三個影像來源匯入 A5。CPU 時脈只由 A6 決定。', fontsize=9, color=D.MUTED)
    d.save('idef0_a0.png')


def context():
    d = D.Idef0('A-0  情境圖：立方懸浮顯示器（HoloCubic）多功能應用', 'A-0', 16, 9.2)
    d.box('A0', 3.9, 3.3, 8.2, 2.6, '執行立方顯示器\n多功能應用', 'A0')
    for f, t in ((.15, '加速度原始資料 (IMU)'), (.38, '選單卡片、影像檔 (JPEG)'), (.62, '影片檔 (MJPEG)'), (.85, '晶片溫度')): d.ext_in('A0', f, t)
    for f, t in ((.2, '系統設定\n(背光、省電)'), (.5, 'App 設定\n(換圖間隔、幀率、切換)'), (.8, '手勢門檻\n(傾斜、長按)')): d.ext_ctrl('A0', f, t, y0=1.2)
    for f, t in ((.25, 'LCD 畫面 (RGB565 240×240)'), (.5, '背光 PWM'), (.75, 'CPU 頻率設定')): d.ext_out('A0', f, t)
    for f, t in ((.05, 'ESP32-S3'), (.27, 'QMI8658\n感測服務 G7'), (.5, 'ST7789 LCD\n＋分光稜鏡'), (.7, '儲存裝置')): d.ext_mech('A0', f, t, y1=8.4)
    d.ext_mech('A0', .86, '像素管線\n加速器 (VHDL)', y1=8.4, color=D.WARM, dashed=True)
    d.ax.text(0.3, 8.9, '目的：以 MIAT 方法逆向重構 HoloCubic_AIO 的相簿、影片與 JPEG 解碼功能。觀點：韌體設計者。', fontsize=8.5, color=D.MUTED)
    d.save('idef0_a-0.png')


def level2():                                               # A2, A3 and A5 with the same arrows as in A0
    W, H = 3.6, 1.6
    D.idef0_chain('A2  管理應用程式', 'A2',
        [('A21', 2.0, 2.4, W, H, '選單導覽', 'A21'), ('A22', 7.6, 4.6, W, H, '啟動應用程式', 'A22'), ('A23', 13.2, 6.8, W, H, '結束應用程式', 'A23')],
        [('A21', 0.5, '選單卡片 (JPEG)')],
        [('A21', 0.5, '手勢：左 / 右傾', 1.2), ('A22', 0.7, '手勢：前傾長按', 1.2), ('A23', 0.35, '手勢：後傾長按', 1.2), ('A23', 0.75, '離開請求（A3、A4）', 1.9)],
        [('A21', 0.75, '選單影像、解碼請求'), ('A22', 0.75, '執行模式（進入）'), ('A23', 0.5, '執行模式（返回）、選單影像')],
        [('A21', 0.5, 'ESP32-S3', 9.8), ('A22', 0.5, '儲存裝置', 9.8), ('A23', 0.5, 'ESP32-S3', 9.8)],
        [('A21', 0.35, 'A22', 'T', 0.3, {'label': '目前 App g_app'})], 'idef0_a2.png', h=10.8)
    D.idef0_chain('A3  播放相簿', 'A3',
        [('A31', 2.6, 2.4, W, H, '判斷換圖', 'A31'), ('A32', 8.2, 4.6, W, H, '選擇下一張影像', 'A32'), ('A33', 13.6, 6.8, W, H, '載入影像檔', 'A33')],
        [('A33', 0.75, '影像檔 (JPEG)')],
        [('A31', 0.12, '執行模式', 1.2), ('A31', 0.45, '手勢：左 / 右傾', 1.2), ('A31', 0.85, '換圖間隔 3 s', 1.8)],
        [('A31', 0.8, '離開請求（沒有影像）'), ('A33', 0.4, 'JPEG 影像、解碼請求')],
        [('A31', 0.5, '系統時鐘', 9.8), ('A32', 0.5, '儲存裝置', 9.8), ('A33', 0.5, '儲存裝置', 9.8)],
        [('A31', 0.4, 'A32', 'T', 0.4, {'label': '換圖請求、方向'}), ('A32', 0.5, 'A33', 'L', 0.35, {'label': '影像路徑'})], 'idef0_a3.png', h=10.8)
    W, H = 3.0, 1.5
    D.idef0_chain('A5  解碼 JPEG 影像（虛線＝硬體加速，模擬驗證）', 'A5',
        [('A51', 1.4, 2.2, W, H, '解析檔頭', 'A51'), ('A52', 5.4, 4.0, W, H, '熵解碼與反量化', 'A52'), ('A53', 9.4, 5.8, W, H, '反離散餘弦轉換', 'A53'), ('A54', 13.4, 7.6, W, H, '色彩空間轉換', 'A54'), ('A55', 17.4, 9.4, W, H, '輸出像素區塊', 'A55')],
        [('A51', 0.5, 'JPEG 影像')], [],
        [('A55', 0.5, 'LCD 畫面')],
        [('A51', 0.5, 'ESP32-S3', 12.4), ('A52', 0.5, 'ESP32-S3', 12.4), ('A53', 0.25, 'ESP32-S3', 12.4), ('A53', 0.68, '像素管線 G531', 12.4, D.WARM, True), ('A54', 0.25, 'ESP32-S3', 12.4), ('A54', 0.68, '像素管線 G533', 12.4, D.WARM, True), ('A55', 0.5, 'ST7789 SPI 驅動', 12.4)],
        [('A51', 0.3, 'A52', 'T', 0.4, {'label': '霍夫曼表、量化表、尺寸'}), ('A51', 0.7, 'A52', 'L', 0.5, {'label': '熵編碼資料', 'lpos': (4.5, 3.2)}), ('A52', 0.5, 'A53', 'L', 0.5, {'label': 'DCT 係數 6×64'}), ('A53', 0.5, 'A54', 'L', 0.5, {'label': 'YCbCr 樣本 384'}),
         ('A54', 0.5, 'A55', 'L', 0.5, {'label': 'RGB565 MCU 16×16'}), ('A55', 0.25, 'A52', 'T', 0.75, {'label': '下一個 MCU', 'via': [('x', 20.9), ('y', 3.5)], 'lpos': (17.0, 3.25)})], 'idef0_a5.png', w=22, h=13.2)


def a4():
    W, H = 3.3, 1.6
    D.idef0_chain('A4  播放影片', 'A4',
        [('A41', 1.9, 2.4, W, H, '處理影片手勢', 'A41'), ('A42', 6.3, 4.5, W, H, '開啟影片檔', 'A42'),
         ('A43', 10.7, 6.6, W, H, '擷取 JPEG 幀', 'A43'), ('A46', 15.1, 8.7, W, H, '判斷呈現時間', 'A46')],
        [('A42', 0.6, '影片檔 (MJPEG)')],
        [('A41', 0.15, '執行模式', 1.2), ('A41', 0.55, '手勢：左 / 右傾', 1.2), ('A42', 0.75, '自動切換', 1.2), ('A46', 0.75, '影片幀率、系統時鐘', 1.2)],
        [('A42', 0.8, '離開請求（沒有影片）'), ('A46', 0.3, '到期的 JPEG 幀、解碼請求'), ('A46', 0.7, '每幀剩餘時間（給 A6）')],
        [('A42', 0.5, '儲存裝置', 12.0), ('A43', 0.5, '串流緩衝 2.5 KB', 12.0)],
        [('A41', 0.4, 'A42', 'T', 0.35, {'label': '開檔請求、方向'}),
         ('A42', 0.5, 'A43', 'L', 0.4, {'label': '影片串流'}),
         ('A43', 0.4, 'A46', 'L', 0.4, {'label': 'JPEG 幀', 'lpos': (14.75, 7.05)}),
         ('A43', 0.75, 'A42', 'T', 0.15, {'label': '檔尾', 'via': [('x', 14.5), ('y', 3.9)], 'lpos': (14.05, 7.65)})],
        'idef0_a4.png', w=21.5, h=12.6)


def a6():
    D.idef0_chain('A6  管理 CPU 時脈', 'A6',
        [('A61', 6.0, 2.8, 4.2, 1.7, '選擇 CPU 頻率', 'A61')],
        [('A61', 0.3, '每幀剩餘時間（A46）'), ('A61', 0.7, '晶片溫度')],
        [('A61', 0.3, '週期 100 ms', 1.2), ('A61', 0.75, '溫度上限、閒置時間', 1.2)],
        [('A61', 0.5, 'CPU 頻率 240 / 160 / 80 MHz')],
        [('A61', 0.5, 'ESP32-S3', 6.0)], [], 'idef0_a6.png', w=16, h=6.8)


def physical():
    fig, ax = D.new_fig(18.6, 10.2)
    ax.text(0.3, 0.45, '實體架構（量測用的方塊）', fontsize=13, weight='bold', color=D.INK, va='center')
    def blk(x, y, w, h, title, body, ec=D.INK, dashed=False):
        ax.add_patch(FancyBboxPatch((x, y), w, h, boxstyle='round,pad=0.02,rounding_size=0.12', fc=D.BOX, ec=ec, lw=1.4, ls='--' if dashed else '-'))
        ax.text(x + 0.2, y + 0.32, title, fontsize=10.5, weight='bold', color=ec, va='center')
        ax.text(x + 0.2, y + 0.65, body, fontsize=8.6, color=D.INK, va='top', linespacing=1.4)
    blk(6.5, 1.4, 5.6, 4.9, 'ESP32-S3R8（Waveshare ESP32-S3-LCD-1.3）',
        'Xtensa LX7 雙核 240 MHz\nSRAM 512 KB、PSRAM 8 MB\n\n控制器　grafcet.c（G0～G6，合成）\n感測服務　G7（獨立的工作）\n資料路徑　datapath.c（A11～A61）\n解碼器　fastdec.c（tjpgd.c 解析檔頭）\n硬體抽象層　hal_esp32.cpp 與驅動', ec=D.ACC)
    blk(14.1, 1.4, 4.2, 1.6, 'ST7789 LCD 1.3"', '240×240，RGB565\nSPI 40 MHz')
    blk(14.1, 3.6, 4.2, 1.3, '分光稜鏡', '反射成懸浮影像', ec=D.MUTED)
    blk(14.1, 5.6, 4.2, 1.6, 'QMI8658 六軸感測器', 'I2C 400 kHz，位址 0x6B')
    blk(0.4, 1.4, 3.7, 1.6, 'Flash 16 MB', '程式、影片與相片\n（兩個版本用同一份）')
    blk(0.4, 4.2, 3.7, 1.6, 'USB-C（CH343）', '燒錄、量測紀錄')
    blk(6.5, 7.3, 5.6, 1.5, '像素重建加速器（VHDL）', 'pixpipe_top：G53、G531、G533\n以 GHDL 驗證，不在這塊板子上', ec=D.WARM, dashed=True)
    def wire(pts, label, lx, ly, ha='left', color=D.LINE):
        D.poly(ax, pts, color=color); ax.text(lx, ly, label, fontsize=8, color=color, ha=ha, va='center')
    wire([(12.1, 2.2), (14.1, 2.2)], 'SPI、背光 PWM', 12.2, 1.95)
    wire([(16.2, 3.0), (16.2, 3.6)], '', 0, 0, color=D.MUTED)
    wire([(14.1, 6.1), (12.1, 6.1)], 'I2C', 12.9, 5.85)
    wire([(4.1, 2.2), (6.5, 2.2)], '讀檔', 5.3, 1.95, ha='center')
    wire([(6.5, 5.0), (4.1, 5.0)], 'UART 115200', 5.3, 4.75, ha='center')
    D.poly(ax, [(9.3, 6.3), (9.3, 7.3)], color=D.WARM, ls='--')
    ax.text(9.45, 6.8, '係數 RAM、像素 RAM、START／FINISH', fontsize=8, color=D.WARM, va='center')
    ax.text(0.3, 9.4, '原版 HoloCubic：ESP32-PICO-D4、MPU6050、ST7789、microSD。', fontsize=8.6, color=D.MUTED, va='center')
    D.save(fig, 'phys_arch.png')


def g4():
    note = D.Grafcet.note
    step = D.Grafcet.step
    D.Grafcet.note = lambda self, *a, **k: None                 # the text explains it; figures stay clean
    D.Grafcet.step = lambda self, n, x, y, act=None, **k: step(self, n, x, y, act.replace('（P5，12/18）', '') if act else act, **k)
    D.g4(); D.g6()
    g = D.Grafcet('G7  感測服務（與 G0 並行）', 12.6, 4.7)
    g.step(70, 2.5, 1.2, None, initial=True)
    g.trans(70, 71, 2.5, 2.0, '下一個 10 ms 的節拍')
    g.step(71, 2.5, 2.9, '讀一次感測器\n存成最新的一筆（A11 取用）')
    g.trans(71, 70, 2.5, 3.8, '=1', lane=10.6, drop=0.15)
    g.save('grafcet_g7.png')
    D.Grafcet.note, D.Grafcet.step = note, step


def numbers():                                              # (from, to) -> T43b ...: read from core/grafcet.c, so that figure and listing agree
    import re
    src = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'core', 'grafcet.c'), encoding='utf-8').read(); t = {(70, 71): 'T70', (71, 70): 'T71', (52, 53, 54): 'T52a', (55, 53, 54): 'T55a', (53, 54, 55): 'T53'}
    for n, a, b in re.findall(r'/\* (T\d+\w?) +(\d) -> (\d)\b', src): t.setdefault((int(a), int(b)), n)
    for a, b, n in re.findall(r'\{ x(\d\d) = 0; +x(\d\d) = 1; +\}\s*/\* (T\d+\w?)', src): t.setdefault((int(a), int(b)), n)
    return t


T_NO = numbers()
def _numbered(self, src, dst, x, y, cond, *a, **k):         # the number stands small above the condition
    f = lambda v: tuple(v) if isinstance(v, (list, tuple)) else (v,)
    n = T_NO.get(f(src) + f(dst)); cx = k.get('cx')
    if n is None and max(f(src)) < 100: sys.exit('no transition %s -> %s in grafcet.c' % (src, dst))
    trans0(self, src, dst, x, y, cond, *a, **k)
    low = k.get('drop') == 0.0 or k.get('and_conv')
    if n: self.ax.text((cx if cx is not None else x + 0.28) + (0.42 if cond == '=1' else 0), y if cond == '=1' else y + 0.21 if low else y - 0.2, n, ha='left', va='center', fontsize=6.4, color=D.MUTED)
trans0 = D.Grafcet._trans
D.Grafcet._trans = _numbered


init = D.Grafcet.__init__
D.Grafcet.__init__ = lambda self, title, *a, **k: init(self, title.replace('（CPU 頻率的唯一擁有者，P5）', '（A6）').replace('GRAFCET', 'G'), *a, **k)
context(); D.idef0_level2(); level2(); a4(); a6(); physical()
D.g0(); D.g1(); D.g2(); D.g3(); D.g5(); D.g5hw(); g4()
SCALE = 1.17; a0(); SCALE = 1.1; D.g53()
