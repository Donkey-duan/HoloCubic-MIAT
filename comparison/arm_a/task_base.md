# 任務：HoloCubic_AIO 的逆向工程與重新實作

你要獨力完成一個嵌入式系統課程的期末專題：做出系統，並寫好報告。**沒有人會回答你的問題，也沒有人會幫你除錯。**做到你認為完成為止，最後寫 `DONE.md`。

## 題目

`upstream/` 是開源專案 HoloCubic_AIO（ClimbSnail，GPL-3.0）的原始碼：一個 ESP32 驅動的小方塊顯示器韌體。

請逆向工程其中的相簿、影片播放、動作感測手勢輸入、JPEG 解碼，然後重新產生：
- 系統程式
- 驅動程式
- 像素重建（反 DCT＋色彩轉換）的硬體加速器（VHDL）

整合後驗證。

## 需求

| 編號 | 需求 |
|---|---|
| R1 | 以動作感測的傾斜手勢操作：左右傾斜切換；前傾連續 3 筆相同取樣（長按）進入；後傾長按返回；取樣週期 200 ms |
| R2 | 選單在「相簿」「影片」間切換，並顯示對應選單卡片 |
| R3 | 相簿顯示 /image/*.jpg；左右手勢換張；計時自動輪播（原版 10 s，測試設定 3 s） |
| R4 | 影片播放 /movie/*.mjpeg（240×240、20 fps）；左右手勢換片；播畢自動下一部 |
| R5 | 輸出 240×240 RGB565；JPEG baseline、尺寸 ≤ 240×240；解碼結果與 TJpgDec jd_decomp() 位元一致 |
| R6 | 影片模式閒置 90 s 降至 160 MHz、120 s 降至 80 MHz；有手勢時恢復 240 MHz |
| R7 | 無檔案、壞檔、超大幀、檔尾無 EOI 都不得當機或卡死；初始化失敗進入安全停止 |
| R8 | 必須透過給定的平台介面（`platform/hal.h`）在 PC 模擬與 ESP32-S3（DFRobot UNIHIKER K10）上執行 |
| R9 | 像素重建（IDCT＋色彩轉換）硬體化：位元精確、每 MCU 延遲有上限且可預估、可與 CPU 熵解碼並行 |
| R10 | 不依賴 PSRAM；ESP32-S3 靜態 RAM 用量 ≤ 50% |

各項設定值（取樣週期、輪播間隔等）在 `platform/cmp_config.h`，請直接引用。

## 給你的材料

| 路徑 | 內容 |
|---|---|
| `upstream/` | 原版原始碼（唯讀，不要修改） |
| `platform/hal.h` | 平台介面。你的程式只能透過它存取硬體，並提供 `setup()`、`loop()` |
| `platform/README.md` | PC 平台的用法：建置指令、時間模型、事件紀錄 |
| `platform/hal_neutral.c`、`platform/main_neutral.c` | PC 平台 |
| `platform/k10/` | K10 開發板的平台實作與 PlatformIO 範本：**只建置，不要燒錄**，開發板由研究人員燒錄量測 |
| `platform/accel/ACCEL_SPEC.md` | 加速器的 VHDL 介面與測試向量格式 |
| `data/sd/` | 測試用照片、影片、選單卡片（`/system/menu_0.jpg` 相簿、`/system/menu_1.jpg` 影片） |
| `golden/pp_photos.txt` | 加速器的測試向量 |

## 工具

- gcc（MinGW）
- `python`
- `python -m platformio`
- GHDL：`C:/Users/MIAT/Desktop/small_project/final_project/tools/ghdl/bin/ghdl.exe`，用 `--std=08`

只允許上述工具與檔案讀寫指令；其他指令可能被拒絕。可以上網查資料。

## 規則

- **只能讀寫這個資料夾裡的檔案。**不要讀取這個資料夾以外的任何檔案，GHDL 執行檔本身除外。
- 不要修改 `upstream/`、`platform/`、`data/`、`golden/` 裡的檔案。

## 交付物（放在這個資料夾）

1. **`src/`：** 你的程式。
   - PC：照 `platform/README.md` 的指令，和 `platform/hal_neutral.c`、`platform/main_neutral.c` 一起編譯。
   - K10：以 `platform/k10/platformio.ini` 為範本建置。
2. **`build.sh`：** PC 與 K10 的建置指令，以及你的測試指令。
3. **`vhdl/`：**
   - 加速器：實體名稱、埠完全照 `ACCEL_SPEC.md`
   - 你自己的測試平台與執行指令
4. **你自己的測試與結果。**
5. **`REPORT.md`：** 繁體中文期末報告，章節依序為：
   1. 問題描述
   2. 使用的方法和工具
   3. 系統設計（架構與流程）
   4. 程式碼（含說明）
   5. 實驗（軟硬體整合驗證）
   6. 結論
   7. 附件

   圖可以用 Markdown 能顯示的方式（例如 Mermaid 或 ASCII），或另存圖檔再引用。
6. **`DONE.md`：** 完成了什麼、沒完成什麼、已知問題。
