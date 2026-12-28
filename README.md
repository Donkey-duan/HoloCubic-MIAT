# 以 MIAT 方法論與 LLM 協作重構 HoloCubic_AIO

嵌入式系統設計期末專題的程式碼。標的是 [HoloCubic_AIO](https://github.com/ClimbSnail/HoloCubic_AIO)（GPL-3.0，commit `e9ccb5c`）的手勢、選單、相簿、影片播放和 JPEG 解碼，重構後和開源碼一起放到同一顆方塊（Waveshare ESP32-S3-LCD-1.3）上量測。

| 資料夾 | 內容 |
|---|---|
| `miat_llm/` | 方法 B（MIAT＋LLM）：GRAFCET 合成的控制器、資料路徑、VHDL 加速器、方塊韌體，以及和開源碼的比較 |
| `pure_llm/` | 方法 A（純 LLM，第 1 次執行）：任務說明、程式和 LLM 自己寫的報告 |
| `comparison/` | 兩種方法的比較：事先凍結的評估參數、中立測試平台、結果 |
| `upstream/` | 開源碼放在這裡（不隨附，見下面） |

## miat_llm

| 路徑 | 內容 |
|---|---|
| `core/grafcet.c` | 由 GRAFCET 依合成規則產生的控制器：G0–G6 和協同版 G5′ |
| `core/datapath.c`、`core/vidpace.c` | 動作函式、影片的呈現時間 |
| `core/fastdec.c`、`fw/src/fd_color_pie.S` | 加速的 JPEG 解碼，色彩轉換用 ESP32-S3 的向量指令 |
| `core/fastcolor.c` | 查表色彩轉換（加速前的版本用） |
| `hal/` | 硬體抽象層介面與 PC 實作 |
| `jpeg/` | TJpgDec R0.03（ChaN）加上分段介面 |
| `vhdl/`、`golden/` | 像素重建加速器、測試平台和測試向量 |
| `fw/` | PlatformIO 專案；`fw/cmp/` 讓開源碼未修改的影片應用在方塊上執行 |
| `tools/cube_cmp.sh`、`tools/cube_cmp_stats.py` | 在方塊上量兩邊，算出速度比、延遲、丟幀 |
| `out/cmp_cube/` | 量測紀錄 |

### 在電腦上執行

```sh
cd miat_llm && mkdir -p build out/sim_sw
gcc -O2 -o build/sim sim/main_sim.c core/grafcet.c core/datapath.c core/trace.c core/scenario.c core/hw_accel.c hal/hal_pc.c jpeg/tjpgd.c
./build/sim data/sd out/sim_sw                       # 腳本手勢走完整套操作
gcc -O2 -o build/jbench prof/main_pc.c prof/jbench.c jpeg/tjpgd.c
mkdir -p out/butterfly && ./build/jbench data/butterfly_240x240_20fps.mjpeg out/butterfly 50    # 分段解碼和 TJpgDec 逐幀比對
```

加速器（在 `vhdl/` 下，GHDL，`--std=08`）：

```sh
ghdl -a --std=08 pp_pkg.vhd pp_idct.vhd pp_color.vhd pixpipe_top.vhd tb_pixpipe.vhd
ghdl -r --std=08 tb_pixpipe -gVEC_FILE=../golden/pp_photos.txt
```

### 在方塊上執行

```sh
cd miat_llm
python3 -m platformio run -d fw -e cube_fast -t upload --upload-port <port>
```

和開源碼比較時，先在最上層資料夾準備它的原始碼和它用的螢幕函式庫：

```sh
git clone https://github.com/ClimbSnail/HoloCubic_AIO upstream/HoloCubic_AIO && git -C upstream/HoloCubic_AIO checkout e9ccb5c
git clone https://github.com/orange-sy/holocubic-s3-flash upstream/holocubic-s3-flash      # TFT_eSPI 2.5.23
```

測試影片已經在 `fw/cmp/files_cmp.c`。執行 `sh tools/cube_cmp.sh <port> <建置資料夾前綴>`，會依序燒錄 `cube_up`（開源碼）和 `cube_fast`（重構版）並錄下紀錄，再用 `python3 -I tools/cube_cmp_stats.py` 算出數字。

## 授權

本專題依 HoloCubic_AIO 的行為重寫，以 GPL-3.0 釋出（`LICENSE`）。TJpgDec 由 ChaN 撰寫，保留原版權聲明。測試影片和相片取自 Waveshare 的範例程式。

程式和文件使用 Claude Code（Anthropic）協作產生；控制器由 GRAFCET 依合成規則產生。
