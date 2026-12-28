# HoloCubic_AIO 相簿／影片播放器之逆向工程與軟硬體協同重新實作

嵌入式系統課程期末專題報告

---

## 1. 問題描述

### 1.1 背景

HoloCubic_AIO（ClimbSnail，GPL-3.0）是以 ESP32 驅動的小方塊顯示器韌體，用一顆 240×240 的 TFT 螢幕配合 MPU6050 六軸感測器，以「傾斜方塊」當作輸入。原始碼放在 `upstream/`，基於 Arduino、LVGL、FreeRTOS 與 TJpgDec，功能很多（天氣、時鐘、檔案管理……）。

本專題只取其中四部分做逆向工程，並在新的平台介面上重新實作：

1. **動作感測手勢輸入**（`src/driver/imu.cpp`、`HoloCubic_AIO.cpp`）
2. **相簿**（`src/app/picture/picture.cpp`）
3. **影片播放**（`src/app/media_player/media_player.cpp`、`mjpeg_decoder.cpp`）
4. **JPEG 解碼**（`lib/TJpg_Decoder/src/tjpgd.c`，TJpgDec R0.03）

另外要把 JPEG 解碼中最耗計算的**像素重建**（反 DCT＋YCbCr→RGB565）改成硬體加速器（VHDL），並和 CPU 端的熵解碼並行。

### 1.2 需求

| 編號 | 需求 | 本作品對應 |
|---|---|---|
| R1 | 傾斜手勢：左右傾斜切換；前傾連續 3 筆相同取樣進入；後傾長按返回；取樣 200 ms | `src/gesture.c`、`src/main.c` |
| R2 | 選單在「相簿」「影片」間切換並顯示選單卡片 | `src/main.c` |
| R3 | 相簿：/image/*.jpg，左右換張，自動輪播（測試 3 s） | `src/app_album.c`＋`src/viewer.c` |
| R4 | 影片：/movie/*.mjpeg，240×240、20 fps，左右換片，播畢自動下一部 | `src/app_video.c`、`src/mjpeg.c` |
| R5 | 240×240 RGB565 輸出；baseline JPEG ≤ 240×240；與 TJpgDec `jd_decomp()` 位元一致 | `src/jpeg_dec.c`、`src/pixpipe.c` |
| R6 | 影片閒置 90 s → 160 MHz、120 s → 80 MHz；有手勢恢復 240 MHz | `src/app_video.c` |
| R7 | 無檔、壞檔、超大幀、無 EOI 不當機不卡死；初始化失敗進入安全停止 | 全部模組 |
| R8 | 只透過 `platform/hal.h`，在 PC 模擬與 ESP32-S3（UNIHIKER K10）執行 | `src/*`、`k10/platformio.ini` |
| R9 | 像素重建硬體化：位元精確、每 MCU 延遲有上限且可預估、可與 CPU 熵解碼並行 | `vhdl/pixpipe_top.vhd`、`src/pixpipe.c` |
| R10 | 不依賴 PSRAM；ESP32-S3 靜態 RAM ≤ 50 % | 全部靜態配置，實測 19.8 %（CR1 後） |
| CR1 | 第三個應用「投影片」：/slide/*.jpg 每張 `SLIDE_SWITCH_MS`、循環、左右換張、後傾返回；相簿與影片行為不變 | `src/app_slide.c`、`src/viewer.c`（第 5.8 節） |

設定值（取樣週期、輪播間隔、fps、閒置時間）都直接引用 `platform/cmp_config.h`。

### 1.3 限制

- 程式只能透過 `hal.h` 存取硬體，並提供 `setup()` / `loop()`（Arduino 風格）。
- PC 平台使用**虛擬時間**：`loop()` 每返回一次加 50 µs，每次呼叫 `hal_millis()` 加 10 µs。解碼本身不花虛擬時間，所以任何「等待」都必須寫成依 `hal_millis()` 推進的非阻塞狀態機；單一 `loop()` 若 5 秒（真實時間）沒返回，就會被判定為 hang。
- 開發板只能建置、不能燒錄，所以 K10 上的行為只能用靜態分析與 PC 模擬來推論（見第 6 章的限制）。

---

## 2. 使用的方法和工具

### 2.1 方法

1. **逆向工程**：逐行閱讀原版原始碼，整理出可觀察的行為規格（手勢判定表、狀態轉移、計時、錯誤處理），並把原版的缺陷與副作用另外記下來（第 3.2 節）。
2. **以參考實作作為測試預言（test oracle）**：TJpgDec 原始碼不改動，只在**測試程式**中編譯成參考解碼器，和自寫的解碼器逐像素比對；產品程式碼（`src/`）完全不包含 TJpgDec。
3. **軟硬體分割**：先剖析解碼時間分佈（第 5.5 節），把占比最大、規則且資料無關的 IDCT＋色彩轉換放到硬體，熵解碼（位元串流、分支多）留在 CPU。
4. **同一規格三層實作**：C 算術核心（`pixpipe.c`）＝ 加速器的規格；C 暫存器層級模型＝驅動程式的對象；VHDL＝硬體。三者都和 TJpgDec 比對。
5. **情境式系統測試**：自動產生動作感測情境與損壞的 SD 卡內容，在 PC 平台執行並檢查事件紀錄（`frame`、`open`、`cpu`、`log`）。
6. **故障注入**：故意把錯誤植入 VHDL 的副本，確認測試平台真的抓得到。

### 2.2 工具

| 工具 | 用途 |
|---|---|
| gcc（MinGW-w64） | PC 版建置、單元與整合測試程式 |
| Python 3 | 系統測試產生器與檢查器、ELF 記憶體分析、MJPEG 切幀 |
| PlatformIO（espressif32 6.13.0，Arduino-ESP32 2.0.17） | K10 韌體建置（只建置） |
| GHDL 6.1（`--std=08`） | VHDL 分析、模擬與測試平台 |
| TJpgDec R0.03（`upstream/`，唯讀） | 只用在測試：位元一致性的參考 |

---

## 3. 系統設計（架構與流程）

### 3.1 逆向工程結果：原版行為

**手勢（`IMU::getAction()`，每 200 ms 由 FreeRTOS timer 觸發一次）**

| 條件（依序判斷） | 動作 |
|---|---|
| `ay > 4000` | TURN_LEFT |
| `ay < -4000` | TURN_RIGHT |
| `1000 < |ay| ≤ 4000` | SHAKE |
| 以上皆否且 `ax > 5000` | UP |
| 以上皆否且 `ax < -5000` | DOWN |

- 結果放進 5 格環形歷史。若最新 3 筆相同，UP 升級為 **GO_FORWARD**（進入）、DOWN 升級為 **RETURN**（返回），並把較舊的 2 筆清成 UNKNOWN，所以持續前傾時，第 3 筆觸發一次，之後每 2 筆再觸發一次。
- 左右手勢**每一筆取樣**都會產生（持續傾斜就會連續切換）；K10 的平台層用 roll latch 避免連發，這是平台的責任。
- 每個動作只交給 `main_process()` 一次，處理完就清回 UNKNOWN。

**選單（`AppController::main_process`）**：TURN_LEFT → 下一個 app、TURN_RIGHT → 上一個 app、GO_FORWARD → 執行 `app_init` 並進入；在 app 內所有動作交給 app 的 `process`；app 呼叫 `app_exit()` 後回選單。

**相簿（`picture.cpp`）**：TURN_RIGHT → 下一張（方向 +1）；TURN_LEFT → 上一張（方向 −1）；`millis() - 上次顯示 ≥ switchInterval`（預設 10000 ms）就依**最後一次的方向**換下一張；RETURN 退出；沒有檔案就直接退出。

**影片（`media_player.cpp`）**：進入時 CPU 240 MHz；任何非 UNKNOWN 的動作都更新 `preTriggerKeyMillis` 並設回 240 MHz；閒置 ≥ 90 s 且頻率 > 160 → 160 MHz，閒置 ≥ 120 s 且頻率 > 80 → 80 MHz；左右換片；檔案讀完依 `switchFlag=1` 播放同方向的下一部。

**MJPEG（`mjpeg_decoder.cpp`）**：每次讀 2500 B 放進 20000 B 緩衝區，直接搜尋 `FF D9` 切出一幀，複製到 10000 B 的 JPEG 緩衝區，再呼叫 `TJpgDec.drawJpg()`。

**TJpgDec 的設定**：`JD_FORMAT 1`（RGB565）、`JD_FASTDECODE 1`（32 位元工作暫存器）、`JD_USE_SCALE 1`、`JD_TBLCLIP 0`，工作區 3500 B（`TJPGD_WORKSPACE_SIZE`）。

### 3.2 原版的缺陷與本作品的處理

| 原版行為 | 問題 | 本作品 |
|---|---|---|
| MJPEG 讀檔迴圈在檔尾沒有 `FF D9` 時，`file->read()` 一直回傳 0 | **無窮迴圈（卡死）** | 依 JPEG 語法切幀的有限狀態機，檔尾一定回報 `MJ_END` |
| 幀 > 10000 B 時不複製，但仍以 `pos+2` 長度解碼舊緩衝區 | 顯示上一幀殘影或垃圾 | 幀 > 16 KB 時整幀略過（`MJ_SKIP`），串流保持同步 |
| 直接搜尋 `FF D9` | 標頭區（DQT／COM）可能剛好出現 `FF D9` | 依區段長度跳過標頭，只在熵編碼資料中辨識標記 |
| 相簿 `pfile` 一開始就指向第 2 個檔，第一次重新整理又前進一格 | 進入後第一張不是 photo1 | 進入時立即顯示第一張 |
| `picture_process` 內 `delay(300)`、選單 `vTaskDelay(200)`、換片 `vTaskDelay(400)` | 阻塞主迴圈，取樣實際上不是 200 ms | 全部改成非阻塞，取樣嚴格每 200 ms |
| 第二個 SHAKE 判斷用的是從未寫入的 `action_info.v_ax` | 死碼 | 不實作，並在程式註解說明 |
| 影片沒有節拍控制，能解多快就播多快 | 播放速度隨 CPU 頻率改變 | 依 `hal_millis()` 以 1000/`VIDEO_FPS` ms 排程；落後時從現在重新排程 |
| 退出影片時 CPU 維持 80/160 MHz | 選單變慢 | 退出影片時恢復 240 MHz |
| MPU6050 初始化失敗只印訊息、繼續執行 | 沒有輸入裝置卻照常運作 | 安全停止（R7） |

### 3.3 整體架構

```mermaid
flowchart TB
  subgraph APP["應用層 (src/)"]
    MAIN["main.c<br/>控制器：取樣排程、選單、安全停止"]
    GES["gesture.c<br/>手勢判定"]
    ALB["app_album.c<br/>相簿"]
    SLD["app_slide.c<br/>投影片（CR1）"]
    VW["viewer.c<br/>共用圖片瀏覽器"]
    VID["app_video.c<br/>影片＋省電"]
    MJ["mjpeg.c<br/>MJPEG 切幀"]
    DISP["display.c<br/>MCU 列緩衝 → LCD"]
    JD["jpeg_dec.c<br/>標頭解析＋熵解碼（CPU）"]
    DRV["pixpipe.c<br/>加速器驅動＋暫存器模型"]
  end
  subgraph HW["硬體"]
    ACC["pixpipe_top.vhd<br/>IDCT＋色彩轉換加速器"]
  end
  HAL["platform/hal.h"]
  PC["hal_neutral.c (PC)"]
  K10["hal_k10.cpp (ESP32-S3)"]
  MAIN --> GES
  MAIN --> ALB
  MAIN --> SLD
  ALB --> VW
  SLD --> VW
  MAIN --> VID
  VID --> MJ
  VW --> DISP
  VID --> DISP
  MAIN --> DISP
  DISP --> JD
  JD --> DRV
  DRV -. "CW/MD 寫入、START/FINISH、PR 讀出" .-> ACC
  MAIN --> HAL
  VW --> HAL
  VID --> HAL
  MJ --> HAL
  DISP --> HAL
  HAL --> PC
  HAL --> K10
```

模組間的相依是單向的：應用層只透過 `hal.h` 碰硬體；解碼器不知道 LCD 的存在（只呼叫輸出回呼）；解碼器透過驅動程式 API 使用加速器，不直接碰硬體。

### 3.4 控制流程

```mermaid
stateDiagram-v2
  [*] --> Init
  Init --> SafeStop: hal_imu_read() < 0 或 pixpipe 自我測試失敗
  Init --> Menu: 顯示 menu_0
  Menu --> Menu: TURN_LEFT / TURN_RIGHT（換卡片）
  Menu --> Album: GO_FORWARD 且 cur = 0 且有照片
  Menu --> Video: GO_FORWARD 且 cur = 1 且有影片
  Menu --> Slide: GO_FORWARD 且 cur = 2 且有投影片（CR1）
  Slide --> Menu: RETURN
  Menu --> Menu: GO_FORWARD 但 app 無法啟動（重畫卡片）
  Album --> Menu: RETURN
  Video --> Menu: RETURN 或沒有可播的影片
  Album --> SafeStop: 感測器連續 25 次讀取失敗（5 s）
  Video --> SafeStop: 感測器連續 25 次讀取失敗（5 s）
  Menu --> SafeStop: 感測器連續 25 次讀取失敗（5 s）
  SafeStop --> SafeStop: 紅色畫面、80 MHz、不再動作
```

每次 `loop()`（不會阻塞）：

```
now = hal_millis()
若 now ≥ next_imu： next_imu += 200；讀感測器 → gesture_update() → act（每筆取樣一個動作）
依狀態：Menu 處理 act ／ app->process(act, now)
```

相簿 `process`：RETURN → 退出；TURN → 換張並記下方向；否則若 `now - shown ≥ PIC_SWITCH_MS` → 依方向換張。

影片 `process`：

```mermaid
flowchart LR
  A["act ≠ UNKNOWN"] -->|是| B["last_act = now；CPU 240"]
  A -->|否| C
  B --> C{"TURN?"}
  C -->|是| D["換片 (方向)"]
  C -->|否| E
  D --> E["省電：閒置 ≥90 s → 160；≥120 s → 80"]
  E --> F{"now ≥ next_frame?"}
  F -->|是| G["mjpeg_next()"]
  G -->|FRAME| H["解碼顯示；next_frame += 50 ms"]
  G -->|SKIP| I["記錄過大幀，下一輪繼續"]
  G -->|END| J["下一部（同方向）；全部不可播 → 回選單"]
  G -->|AGAIN| K["本輪結束（每輪最多掃 64 KB）"]
```

### 3.5 JPEG 解碼與軟硬體分割

```mermaid
flowchart LR
  subgraph CPU["CPU（jpeg_dec.c）"]
    P["SOI 搜尋、區段解析<br/>DQT×Ipsf、DHT、SOF0、DRI、SOS"] --> E["熵解碼<br/>Huffman＋DC 預測＋反量化<br/>→ 6×64 int32 ＋ mode bit"]
  end
  subgraph ACC["加速器（pixpipe）"]
    I["反 DCT（Arai）<br/>或 DC 填滿"] --> C["YCbCr → RGB888 → RGB565<br/>（2×2 像素共用色度）"]
  end
  E -- "CW_EN/MD_EN 寫入另一個 bank" --> I
  C -- "PR_ADDR 讀 256 字" --> O["display.c：16 列緩衝 → hal_lcd_push"]
```

**分割的理由**：在 PC 上量測（第 5.5 節），IDCT＋色彩轉換占解碼時間 **71.8 %**，熵解碼＋反量化占 28.2 %。前者是固定次數的乘加、不依賴資料，很適合硬體；後者是位元串流、分支密集，留在 CPU。

**管線化（R9 的「並行」）**：`jpg_decode()` 對 4:2:0 影像的處理順序是：

```
for 每個 MCU n:
    CPU 熵解碼 MCU n            ← 這時加速器正在處理 MCU n-1
    pp_drv_load(MCU n)          ← 寫進另一個 bank（ping-pong），不影響正在跑的 n-1
    pp_drv_wait(); pp_drv_read(MCU n-1); 輸出 MCU n-1
    pp_drv_start()              ← 加速器開始處理 MCU n
最後：wait / read / 輸出最後一個 MCU
```

錯誤時的輸出和 TJpgDec 完全相同：MCU n 熵解碼失敗時，先把 MCU n−1 輸出，再回傳錯誤碼，這和 TJpgDec「輸出 n−1 → 載入 n 失敗」的可見結果一樣（第 5.1 節的 12 000 多筆損壞輸入驗證過）。

其他取樣格式（4:4:4、4:2:2、灰階）不在加速器的範圍內（規格只要求 H2V2），由 CPU 用同一組算術核心重建，結果一樣位元一致。

### 3.6 加速器微架構

```mermaid
flowchart TB
  subgraph Bank["係數記憶體 2 × 384 × 32b（ping-pong）＋ mode 2 × 6"]
    B0["bank 0"]
    B1["bank 1"]
  end
  Bank -->|"一次讀一行 8 字<br/>（依列 mod 8 切 8 個 RAM）"| ID["8 點 1-D IDCT（組合邏輯）<br/>5 個常數乘法"]
  ID -->|"行結果"| T["轉置緩衝 64×32b"]
  T -->|"一次讀一列 8 字，+32768"| ID
  ID -->|">>8，截成 int16"| S["樣本記憶體 384×16b<br/>Y0..Y3, Cb, Cr"]
  DC["DC 填滿<br/>int16(trunc(c0/256)+128)"] --> S
  S -->|"1 個色度＋4 個 Y／clock"| CC["色彩轉換<br/>3 個常數乘法、/1024 截斷、clip"]
  CC --> PX["像素 RAM 256×16b<br/>PR_DATA 非同步讀"]
```

FSM 與時序：

| 狀態 | 週期數 | 動作 |
|---|---|---|
| IDLE | 1 | 看到 START=1：`run_bank ← load_bank`，`load_bank` 翻轉 |
| BLOCK | 6 × 16 | 每個 block：clock 0–7 做行轉換（mode 1 時略過），clock 8–15 做列轉換或 DC 填滿 |
| COLOR | 64 | 每個 clock 處理 1 個 (Cb, Cr) 與對應的 2×2 個像素 |
| DONE | – | FINISH=1，直到 START=0 才回 IDLE |

**延遲固定為 1 + 96 + 64 = 161 個時脈**（100 MHz 下 1.61 µs），和資料、mode bit 都無關，所以上限就是 161，可以事先算出（R9）。驅動程式的常數 `PP_LATENCY_CLK = 161`。

**位元精確的關鍵**（每一項都有故障注入測試，第 5.4 節）：

- 乘法 `(a*k)>>12`：取 64 位元乘積的低 32 位元（模擬 C 的 int32 溢位），再算術右移。不用 `resize()`，因為 numeric_std 的 `resize` 縮短 signed 時會保留符號位元，和溢位結果不同。
- 列輸出 `(int16_t)(v >> 8)`：先右移再取低 16 位元（溢位時要繞回，不是飽和）。
- DC 填滿 `*tmp / 256`：C 的除法向零截斷（不是 floor），用 33 位元避免 `-INT_MIN` 溢位。
- 色彩 `(1435*cr)/1024`：同樣向零截斷；常數取 `(int)(1.402*1024)` 等截斷值。

**資源與時序的說明**：行／列轉換在一個週期內完成一個 8 點 IDCT（5 個 32×14 位元常數乘法串接加法），在 FPGA 上要達到 100 MHz，可能需要在 IDCT 中間插一級暫存器。這只會讓每個 block 多出 1～2 個週期，延遲仍然固定、可預估（例如變成 1 + 6×18 + 64 = 173）。本作品只在 GHDL 做行為模擬，沒有做合成（見第 6 章）。

### 3.7 記憶體配置（R10）

全部是**靜態配置**，不呼叫 `malloc`，也不使用 PSRAM：

| 物件 | 大小 | 用途 |
|---|---|---|
| `s_mj`（mjpeg_t） | 17 456 B | MJPEG 幀緩衝 16 KB＋1 KB 讀取塊 |
| `J`（jdec_t） | 11 460 B | 解碼器：512 B 輸入、512 B 區段、Huffman 表、量化表、MCU |
| `s_band` | 7 680 B | 一列 MCU（240×16 像素）的 LCD 緩衝 |
| `hw`（加速器模型） | 3 612 B | 2 bank 係數、像素 RAM |
| 其他（檔名表、自我測試、填色線） | ≈ 4 KB | |

照片不整檔載入，而是從檔案以 512 B 串流解碼，所以照片大小不受 RAM 限制。

---

## 4. 程式碼（含說明）

### 4.1 檔案一覽

| 檔案 | 行數 | 說明 |
|---|---|---|
| `src/main.c` | 119 | `setup()`／`loop()`、取樣排程、選單、安全停止 |
| `src/gesture.c/.h` | 73 | 手勢判定（原版 `IMU::getAction()` 的行為） |
| `src/app_album.c` | 17 | 相簿：共用瀏覽器的一組設定（CR1 重構，原本 106 行） |
| `src/viewer.c/.h` | 128 | 共用圖片瀏覽器（相簿與投影片）、目錄列舉（副檔名過濾，大小寫不分） |
| `src/app_slide.c` | 18 | 投影片（CR1）：共用瀏覽器的另一組設定 |
| `src/app_video.c` | 140 | 影片、節拍、省電、換片、錯誤恢復 |
| `src/mjpeg.c/.h` | 151 | 依 JPEG 語法切幀，有工作量上限 |
| `src/display.c/.h` | 83 | MCU 列緩衝、小圖補黑、frame_done |
| `src/jpeg_dec.c/.h` | 554 | baseline JPEG 解碼器（CPU 部分）＋管線控制 |
| `src/pixpipe.c/.h` | 273 | 算術核心（加速器規格）、加速器驅動、暫存器模型 |
| `vhdl/pixpipe_top.vhd` | 263 | 加速器 |
| `vhdl/tb_pixpipe.vhd` | 233 | 測試平台 |
| `k10/platformio.ini` | – | K10 建置設定（照範本） |
| `build.sh` | 74 | 建置與全部測試 |

### 4.2 手勢判定（`src/gesture.c`）

```c
act_t gesture_update(const int16_t acc[3])
{
	act_t a = ACT_UNKNOWN, out;
	if (acc[1] > TH_TURN) a = ACT_TURN_LEFT;            /* 左右優先 */
	else if (acc[1] < -TH_TURN) a = ACT_TURN_RIGHT;
	else if (acc[1] > TH_SHAKE || acc[1] < -TH_SHAKE) a = ACT_SHAKE;
	if (a == ACT_UNKNOWN) {
		if (acc[0] > TH_TILT) a = ACT_UP;
		else if (acc[0] < -TH_TILT) a = ACT_DOWN;
	}
	s_ind = (s_ind + 1) % HIST;  s_hist[s_ind] = a;  out = a;     /* 短按 */
	second = (s_ind + HIST - 1) % HIST;  third = (s_ind + HIST - 2) % HIST;
	if (s_hist[s_ind] == s_hist[second] && s_hist[second] == s_hist[third]) {
		if (a == ACT_UP)   { out = ACT_GO_FORWARD; hold = 1; }      /* 長按：進入 */
		if (a == ACT_DOWN) { out = ACT_RETURN;     hold = 1; }      /* 長按：返回 */
		if (hold) { s_hist[second] = s_hist[third] = ACT_UNKNOWN; } /* 清掉舊紀錄 */
	}
	return out;
}
```

取樣排程在 `main.c` 的 `sample()`：`next_imu += IMU_PERIOD_MS`，以固定相位取樣、不累積漂移；如果落後超過一個週期（例如 K10 上解碼一幀較久），就從現在重新排程，不補取樣。

### 4.3 熵解碼（`src/jpeg_dec.c`）

位元讀取器沿用 TJpgDec `JD_FASTDECODE 1` 的語意，這是損壞資料也能位元一致的關鍵：

```c
static jres_t fill(jdec_t *jd, unsigned need, unsigned *pwbit, uint32_t *pw)
{
	while (wbit < need) {
		if (jd->marker) d = 0xFF;                 /* 遇到標記後：補 1 位元 */
		else {
			if (!jd->dctr) { 重新讀 512 B；讀不到 → JR_INP }
			d = *jd->dptr++; jd->dctr--;
			if (flg) { flg = 0; if (d != 0) jd->marker = d; d = 0xFF; }  /* FF xx：標記 */
			else if (d == 0xFF) { flg = 1; continue; }                     /* FF 00：資料 FF */
		}
		w = w << 8 | d; wbit += 8;
	}
}
```

反量化在建表時就把 Arai 縮放併入（`q × Ipsf[zi]`，Q13），每個係數只要 `(int32)(d × dqf[i]) >> 8`。乘法一律先轉 `uint32_t` 相乘再轉回，避開 C 有號溢位的未定義行為，又能得到和參考實作一樣的繞回結果。區塊若只有 DC（`z == 1`），mode bit 設 1，由加速器做 DC 填滿。

另外**模擬 TJpgDec 的 3500 B 工作區配置**（`pool_alloc`）：需要超過工作區的檔案（例如 3 張量化表）會像參考實作一樣回傳 `JR_MEM1`，而不是「比參考實作多解出來」，這樣位元一致才完整。

### 4.4 加速器驅動（`src/pixpipe.c`）

```c
void pp_drv_load(const int32_t coef[6][64], const uint8_t mode[6]); /* MD_EN×6、CW_EN×384 */
void pp_drv_start(void);              /* START = 1 */
int  pp_drv_busy(void);               /* !FINISH */
void pp_drv_wait(void);               /* 輪詢 FINISH */
void pp_drv_read(uint16_t px[256]);   /* PR_ADDR 0..255，然後 START = 0（release） */
int  pp_drv_init(void);               /* 重設＋自我測試（已知答案＋隨機 MCU 對照核心） */
```

每個暫存器存取都集中在 `hw_cw()`、`hw_md()`、`hw_finish()`、`hw_pr()`、`hw_start()` 這幾個函式。K10 沒有 FPGA，所以它們操作的是和 VHDL 同狀態、同 bank 切換規則的軟體模型；換成真正的 SoC＋FPGA 時，只要把這五個函式改成 MMIO 讀寫，上層不必改。`pp_drv_init()` 自我測試失敗時，系統進入安全停止（R7 的「初始化失敗」）。

### 4.5 MJPEG 切幀（`src/mjpeg.c`）

逐位元組的狀態機：`SOI0 → SOI1 → MK0/MK1（標記）→ LEN0/LEN1 → SEG（依長度跳過）→ ENT（熵資料，FF00/RSTn 繼續）→ EOI`。

- 超過 `MJPEG_FRAME_MAX` 時只繼續掃描不再複製，到 EOI 回報 `MJ_SKIP`。
- 熵資料中出現 `FF D8`（下一幀開始），就把目前這幀交給解碼器，並標記下次從新的 SOI 開始。
- 檔尾若停在熵資料中，就把這幀交出（解碼器會解到資料用完為止），接著回報 `MJ_END`。
- 每次呼叫最多掃描 64 KB，超過就回 `MJ_AGAIN`，保證 `loop()` 有上限地返回。

### 4.6 VHDL（`vhdl/pixpipe_top.vhd`）

實體名稱與埠完全照 `ACCEL_SPEC.md`。核心函式和 C 一一對應：

```vhdl
function mulsh12(a : word_t; k : integer) return word_t is
  variable p : signed(63 downto 0);
begin
  p := a * to_signed(k, 32);
  return shift_right(p(31 downto 0), 12);     -- 低 32 位元 = C 的 int32 溢位
end function;
```

主程序只有一個 clocked process：先處理主機寫入（任何狀態都可以寫 `load_bank`），再跑 FSM。`PR_DATA <= pix(PR_ADDR)` 是組合讀出；`FINISH <= '1' when state = S_DONE`。

---

## 5. 實驗（軟硬體整合驗證）

全部實驗都可以用 `bash build.sh all` 重做，結果存在 `tests/results/`。

### 5.1 解碼器 vs. TJpgDec（R5、R7）

`tests/ref_compare.c` 把 `upstream/.../tjpgd.c` 原封不動編進測試程式（3500 B 工作區、RGB565、無 swap），兩邊解碼同一份輸入，比對**回傳碼**和**整張 240×240 畫面**，兩條重建路徑（加速器驅動、CPU）都要比。

| 輸入 | 數量 | 結果 |
|---|---|---|
| 6 張照片＋2 張選單卡片（兩輪） | 2 × 8 | 全部一致 |
| 兩部影片的每一幀（兩輪） | 2 × 245 | 全部一致 |
| 損壞輸入（隨機位元組、截斷、去掉 EOI、改標頭、在掃描中插入標記、單一位元翻轉），兩個亂數種子 | 18 611 | 全部一致（其中 12 687 筆中途出錯，錯誤碼與已輸出的像素也一致） |
| **合計** | **19 117** | **0 筆不一致** |

### 5.2 CPU／加速器介面 vs. 官方測試向量（R5、R9）

`tests/golden_check.c` 攔截每個 MCU 的加速器輸入（6×(mode＋64 個 int32)）和輸出（256 個 RGB565），和 `golden/pp_photos.txt` 逐一比對：**1350 個 MCU 全部一致**。這同時證明熵解碼器的輸出（加速器的輸入）和官方定義的格式完全相同。

### 5.3 VHDL 模擬（R9）

| 向量檔 | 來源 | 協定 | MCU | 不一致 | 延遲（時脈） | 平均時脈／MCU |
|---|---|---|---|---|---|---|
| `golden/pp_photos.txt` | 官方 | 依序 | 1350 | 0 | 161／161 | 810.0 |
| `golden/pp_photos.txt` | 官方 | **重疊**（跑 n 時寫入 n+1） | 1350 | 0 | 161／161 | **649.1** |
| `golden/pp_photos.txt` | 官方 | 中途重設 | 60 | 0 | 161／161 | 810.1 |
| `build/pp_stress.txt` | TJpgDec 的 static 函式（含 int32 全範圍、溢位） | 依序 | 3000 | 0 | 161／161 | 810.0 |
| `build/pp_video.txt` | 影片每 20 幀取 1 幀 | 重疊 | 2925 | 0 | 161／161 | 649.0 |

- **延遲固定 161 個時脈**（最小值＝最大值），和 mode、資料都無關。
- 依序協定每個 MCU 810 個時脈 = 載入 390 + 運算 161 + 讀出 256 + 交握 3。重疊協定把運算藏在下一個 MCU 的載入時間裡，降到 649 個時脈，**省下的正好是 161 個時脈**。這是「加速器與 CPU 並行」的直接證據：載入 n+1（代表 CPU 熵解碼的產出）和運算 n 同時進行，結果仍然正確。
- 壓力向量的預期值不是由 `pixpipe.c` 產生，而是在測試程式中 `#include "tjpgd.c"`，直接呼叫 TJpgDec 的 `block_idct()` 與 `mcu_output()` 產生，所以和 C 模型是彼此獨立的兩條驗證路徑；同一支程式也確認 C 模型 3000/3000 一致。

### 5.4 測試平台的有效性：故障注入

`vhdl/run_fault_check.sh` 在 VHDL 的副本中植入 5 種細微錯誤：

| 植入的錯誤 | 被偵測到？ | 不一致的 MCU |
|---|---|---|
| IDCT 常數 M13 + 1 | 是 | 107 / 225 |
| DC 填滿用 floor 代替截斷 | 是 | 1 / 225 |
| 樣本 int16 改成飽和而不繞回 | 是（需要壓力向量；真實照片不會溢位） | 1634 / 3000 |
| G 係數 731 → 730 | 是 | 129 / 225 |
| 色度對到錯的 2×2 格 | 是 | 225 / 225 |

第 2 項只影響一個 MCU、第 3 項真實照片根本測不到，這說明了加入壓力向量的必要。

### 5.5 時間分配（軟硬體分割的依據）

`tests/bench_split.c`（x86，753 張影像、169 425 個 MCU，量測時包含計時器本身的開銷）：

| 部分 | µs／MCU | 占比 |
|---|---|---|
| CPU：熵解碼＋反量化 | 0.298 | 28.2 % |
| 移到加速器：IDCT＋色彩轉換 | 0.762 | **71.8 %** |
| 加速器（100 MHz） | 1.61（固定） | – |

加速器本身只要 1.61 µs／MCU。一幀 225 個 MCU，重疊協定下匯流排傳輸加運算約 225 × 6.49 µs ≈ **1.46 ms**，遠低於 20 fps 的 50 ms 幀預算。真正的瓶頸是資料搬移（每 MCU 寫 390 字、讀 256 字），之後可以考慮把係數改成 16 位元打包，或用 DMA。

### 5.6 系統測試（PC 平台，R1–R4、R6、R7）

`tests/system_test.py` 產生 8 個情境（`build/systest/*.csv`）、2 張損壞的 SD 卡與 1 張空卡，執行 `build/app.exe`，從事件紀錄檢查 **45 項，全部通過**（完整輸出見 `tests/results/system_test.txt`）。重點如下：

| 情境 | 驗證內容 | 結果 |
|---|---|---|
| t1 選單＋相簿 | 開機顯示 menu_0（雜湊＝TJpgDec）；左 → menu_1、右 → menu_0；UP、UP、第 3 筆 GO_FORWARD；照片順序 `[0,1,2,3,2,1,0]`（自動、右、左、自動依最後方向）；輪播間隔 3000 ms；後傾 3 筆回選單；每一幀都和 TJpgDec 一致 | 通過 |
| t2 影片 | 第一部 46/46 幀的雜湊依序和 TJpgDec 相同；幀間隔 50 ms（最小、最大都是 50）；播畢自動下一部；左右換片；RETURN 回選單 | 通過 |
| t3 省電 | 進入影片後 90 000 ms → 160 MHz、120 000 ms → 80 MHz（誤差 0 ms），輕微晃動（SHAKE）→ 240 MHz；125 s 內播放 2556 幀 | 通過 |
| t4 損壞的卡 | 截斷、亂碼、漸進式、320 寬、空檔、位元腐蝕、無 EOI 的照片；位元腐蝕、超大幀（20 KB COM）、無 EOI、亂碼、截斷、空的影片：不當機、不卡死；超大幀被略過、其他 45 幀照常播放 | 通過 |
| t5 無可播影片 | 只有亂碼／空的影片 → 回選單；沒有選單卡片 → 顯示替代卡片 | 通過 |
| t6 空卡 | 相簿、影片都無法啟動，留在選單 | 通過 |
| t7 `--fail-imu` | 安全停止：紅色畫面、80 MHz、沒有任何檔案存取 | 通過 |
| t8 手勢細節 | 持續左傾每筆都觸發；1000 < ay ≤ 4000 → SHAKE（選單忽略）；左右優先於前後；長按之後要再 2 筆才會再觸發；app 內的 GO_FORWARD 被忽略 | 通過 |

事件紀錄節錄（t1）：

```
{"t":0,"ev":"frame","tag":"menu0","hash":"BE6C4F4B"}
{"t":1200,"ev":"log","msg":"gesture: TURN_LEFT"}
{"t":1200,"ev":"frame","tag":"menu1","hash":"05F41C98"}
{"t":2800,"ev":"log","msg":"gesture: UP"}
{"t":3000,"ev":"log","msg":"gesture: UP"}
{"t":3200,"ev":"log","msg":"gesture: GO_FORWARD"}
{"t":3200,"ev":"open","path":"/image/photo1.jpg"}
{"t":3200,"ev":"frame","tag":"photo","hash":"98F42B40"}
{"t":6200,"ev":"frame","tag":"photo","hash":"1A47012F"}      ← 3000 ms 自動輪播
```

**一個值得注意的發現**：沒有 EOI 的照片，TJpgDec 本身就無法解出最後一個 MCU（它的 Huffman 解碼每次都預讀 16 位元，最後兩個位元組 `FF D9` 正好是這段預讀的來源）。本作品維持和參考實作相同的行為（顯示 224/225 個 MCU、回報 `input ended`、繼續運作），而不是自行補上 EOI，因為補 EOI 會讓截斷的檔案多出一段亂碼，反而違反位元一致。

### 5.7 K10 建置（R8、R10）

`python -m platformio run -d k10 -e k10`：

```
RAM:   [==        ]  19.8% (used 65000 bytes from 327680 bytes)        ← CR1 之後（之前 19.6 %、64 152 B）
========================= [SUCCESS] =========================
```

靜態 RAM 19.8 %（需求 ≤ 50 %；CR1 只多了 848 B：兩個瀏覽器實例各 812 B，扣掉原本相簿的靜態變數）。其中本程式約 44 KB（見 3.7），其餘是 Arduino／ESP-IDF 本身。程式碼中沒有 `malloc`／`ps_malloc`／`heap_caps_malloc`，所以不依賴 PSRAM（`tests/elf_ram.py` 列出的 RAM 物件都位於內部 SRAM 的資料匯流排區段 0x3FC8_8000–0x3FD0_0000，見 `tests/results/k10_ram.txt`）。同一份 `src/` 不需要任何 `#ifdef` 就能在兩個平台編譯。

### 5.8 變更請求 CR1：投影片

#### 需求

新增第三個應用「投影片」：選單可選（卡片 `/system/menu_2.jpg`）；依序顯示 `/slide/*.jpg`，每張 `SLIDE_SWITCH_MS`（5000 ms），播完從頭開始；左右傾斜手動換張；後傾長按返回選單；**相簿與影片的行為不得改變**；不得修改 `platform/hal.h`。

#### 影響分析

| 模組 | 需要改嗎 | 原因 |
|---|---|---|
| `gesture.c`、`jpeg_dec.c`、`pixpipe.c`、`display.c`、`mjpeg.c`、`app_video.c`、VHDL | 不用 | 手勢、解碼、顯示都和 app 無關 |
| `main.c` | 小改 | app 表多一項；選單卡片標籤與替代卡片顏色多一項；開機訊息 |
| `app_album.c` | 重構 | 投影片和相簿幾乎一樣（讀資料夾、解碼顯示、計時換張、左右換張、RETURN），所以把邏輯抽成 `viewer.c` |
| `app_slide.c` | 新增 | 共用瀏覽器的另一組設定 |
| `platform/` | 不改 | `hal_menu_card(2)` 和 `hal_storage_list("/slide")` 在現有介面中就能使用 |

#### 設計

`viewer_t` 是「一個資料夾的圖片瀏覽器」，設定欄位包括：名稱（log 前綴）、資料夾、frame 標籤、間隔、`keep_dir`。兩個 app 只差在設定：

| 設定 | 相簿 | 投影片 |
|---|---|---|
| 資料夾 | `/image` | `/slide` |
| 間隔 | `PIC_SWITCH_MS`（3000） | `SLIDE_SWITCH_MS`（5000） |
| 自動換張方向 | 跟隨最後一次手動方向（`keep_dir = 1`，原版行為） | 永遠往前（`keep_dir = 0`，「依序、播完從頭」） |
| frame 標籤 | `photo` / `photo_err` | `slide` / `slide_err` |

```c
static viewer_t s_v = { .name = "slide", .what = "slide", .dir = "/slide", .tag = "slide",
                        .tag_err = "slide_err", .interval = SLIDE_SWITCH_MS, .keep_dir = 0 };
static int slide_process(act_t act, uint32_t now) { return viewer_process(&s_v, act, now); }
```

手動換張後計時從頭開始（下一張在 5 s 後），這和相簿相同。選單改成 3 張卡片循環：TURN_LEFT 是 0→1→2→0，TURN_RIGHT 是 0→2→1→0（原版 `(cur ± 1) mod app_num` 的自然延伸）。投影片不改 CPU 頻率；R6 的省電只屬於影片。

#### 相簿與影片「不變」的驗證方法

1. **事件紀錄逐筆比對**：CR1 之前最後一次完整測試的事件紀錄存成基準（`tests/results/baseline_before_cr1/`，8 個情境的 `.csv`＋`.jsonl`）。`tests/compare_logs.py` 用**新程式**重跑同樣的 `.csv`、同樣的 SD 內容，逐筆比較每個事件（時間、開檔、畫面雜湊、CPU 頻率、log 訊息），只忽略開機訊息。

   | 情境 | 結果 |
   |---|---|
   | t1 選單＋相簿、t2 影片、t3 省電 125 s、t4 損壞的卡、t5 無可播影片、t6 空卡、t7 感測器故障 | **完全相同**（共 3 747 個事件） |
   | t8 手勢細節 | 第 9 個事件起不同：原情境在選單連續左傾 8 次，以前 8 mod 2 = 0 停在相簿，現在 8 mod 3 = 2 停在投影片。這是「選單多一張卡片」必然的結果，不是相簿或影片的變化 |

   所以把 t8 改成左傾 3＋3 次（不論 2 或 3 張卡片都回到相簿），原本 45 項系統檢查全部通過。

2. **在 CR1 的測試資料上重跑**：用 `data/sd_cr1`（含原來的相簿與影片檔）重跑 t1、t2、t3 的基準情境，事件紀錄同樣和 CR1 前**逐筆相同**（c4）。

#### 新功能的測試（`tests/system_test_cr1.py`，27 項全部通過）

| 情境 | 驗證內容 |
|---|---|
| c1 | 左傾兩次 → menu2，畫面和 TJpgDec 解 `menu_2.jpg` 相同；進入時立即顯示第 1 張；順序 `[0,1,2,3,0,1]`（循環）；間隔 `[5000,5000,5000,5000,5000]` ms；每張畫面都和 TJpgDec 相同；後傾返回 menu2；沒有 CPU 頻率事件 |
| c2 | 選單從 0 右傾 → 2（反向循環）；右 → 下一張、左 → 上一張、在第 1 張左傾 → 第 4 張；手動換張後 5000 ms 才自動換；左傾後自動仍然往前：順序 `[0,1,2,1,2,1,0,3]` |
| c3 | 選單左 0-1-2-0、右 0-2-1-0 |
| c4 | 相簿、影片、省電的基準情境在 `sd_cr1` 上和 CR1 前逐筆相同 |
| c5 | 截斷、空檔、亂碼的投影片：記錄錯誤後 5 s 照常換下一張，正常的投影片仍然位元一致；非 .jpg 的檔被忽略；缺 `menu_2.jpg` → 替代卡片 |
| c6 | 沒有 `/slide` 資料夾：投影片無法啟動，留在選單 |

#### 資源

K10 靜態 RAM 從 64 152 B（19.6 %）增加到 65 000 B（19.8 %）。加速器、VHDL、解碼器都沒有改動，所以第 5.1–5.5 節的結果（重新執行後）完全相同。

#### 限制

K10 平台內嵌的媒體表（`platform/k10/files_gen.c`）是在 CR1 之前產生的，裡面沒有 `/slide/*` 和 `menu_2.jpg`，而這個檔案不能修改。所以在板子上，選單第 3 張會是黃色的替代卡片，進入時會因為沒有投影片而留在選單。程式本身不必修改：只要平台重新產生內嵌媒體，就能正常運作。

---

## 6. 結論

本專題完成了：

1. **逆向工程**：整理出原版相簿、影片、手勢與 TJpgDec 的行為規格，並找出 9 項原版缺陷（其中「MJPEG 檔尾沒有 EOI 時無窮迴圈」直接違反 R7），在重新實作中逐項修正或記錄下來。
2. **系統程式**：非阻塞的 `setup()`／`loop()` 架構，嚴格 200 ms 取樣、3 s 輪播、20 fps 節拍、90/120 s 降頻，全部靜態配置；PC 與 K10 用同一份程式碼。
3. **驅動程式**：加速器驅動提供 load／start／wait／read 的暫存器層級協定，加上 ping-pong bank 與自我測試；解碼器依「熵解碼 n+1 ∥ 重建 n」的順序使用它。
4. **硬體加速器**：`pixpipe_top` 在 8 685 個 MCU（官方、壓力、影片向量）上全部位元精確，延遲固定 161 個時脈，重疊協定實際省下了 161 個時脈；5 種植入的錯誤全部被測試平台抓到。
5. **驗證**：19 117 筆輸入（含 18 611 筆損壞輸入）與 TJpgDec 0 不一致；45 項系統檢查全部通過。
6. **變更請求 CR1（投影片）**：把相簿的邏輯抽成共用瀏覽器後，新增的 app 只有 18 行設定；27 項 CR1 檢查全部通過，相簿與影片的事件紀錄和變更前逐筆相同（第 5.8 節）。

**限制與未來工作**

- 沒有實機：K10 只建置、沒有燒錄，所以真實的幀率、降頻後的播放速度、K10 平台的 roll latch 與本程式手勢判定的互動，都要等研究人員量測。依原版註解（240 MHz 時一幀約 50 ms）推估，K10 在 240 MHz 時大約能接近 20 fps；降到 80 MHz 時，節拍控制會自動放慢播放，不會丟幀或卡住。
- 加速器只做了行為模擬，沒有合成；單週期的 1-D IDCT 在 100 MHz 下可能需要插入管線級（延遲仍固定，第 3.6 節）。
- K10 上沒有 FPGA，所以驅動的對象是軟體模型；「與熵解碼並行」在 K10 上只是邏輯上的管線順序，真正的並行是在 VHDL 測試平台（重疊協定）中證明的。之後可以把重建工作放到 ESP32-S3 的第二個核心上，作為實體上的並行版本。
- `SLIDE_SWITCH_MS` 已由變更請求 CR1 使用（第 5.8 節）。K10 平台內嵌的媒體（`platform/k10/files_gen.c`，不能修改）沒有 `/slide` 與 `menu_2.jpg`，所以燒錄後的板子上投影片會顯示替代卡片、而且因為沒有檔案無法進入；要等研究人員更新平台的內嵌媒體。

---

## 7. 附件

### 7.1 建置與執行

```sh
bash build.sh pc      # PC：build/app.exe（platform/README.md 的指令）
bash build.sh k10     # K10：k10/.pio/build/k10/firmware.bin（只建置）
bash build.sh test    # 軟體測試 → tests/results/
bash build.sh vhdl    # VHDL 測試平台＋故障注入 → tests/results/vhdl*.txt
bash build.sh all     # 全部

./build/app.exe data/sd <scenario.csv> <events.jsonl> [--fail-imu] [--tail-ms N]
./build/app.exe data/sd_cr1 <scenario.csv> <events.jsonl>     # CR1 的測試資料（含投影片）
bash vhdl/run_tb.sh [向量檔...]
```

### 7.2 目錄

```
src/            系統程式、解碼器、加速器驅動（PC 與 K10 共用）
vhdl/           pixpipe_top.vhd、tb_pixpipe.vhd、run_tb.sh、run_fault_check.sh
k10/            platformio.ini（K10 建置）
tests/          ref_compare.c、golden_check.c、stress_vectors.c、bench_split.c、
                system_test.py、system_test_cr1.py、compare_logs.py、split_mjpeg.py、elf_ram.py、pre_tjpgd.h
tests/results/  ref_compare.txt、golden_check.txt、stress_vectors.txt、system_test.txt、
                bench_split.txt、vhdl.txt、vhdl_faults.txt、k10_build.txt、k10_ram.txt、
                system_test_cr1.txt、regression_cr1.txt、baseline_before_cr1/（CR1 前的事件紀錄）
build.sh        建置與測試
REPORT.md       本報告
DONE.md         完成項目與已知問題
```

### 7.3 需求追溯

| 需求 | 實作 | 驗證 |
|---|---|---|
| R1 | `gesture.c`、`main.c: sample()` | system t1、t8 |
| R2 | `main.c: menu_show()` | system t1、t2 |
| R3 | `app_album.c`、`viewer.c` | system t1、t4；CR1 c4 |
| R4 | `app_video.c`、`mjpeg.c` | system t2、t3、t4 |
| R5 | `jpeg_dec.c`、`pixpipe.c`、`display.c` | ref_compare、golden_check、system 幀雜湊 |
| R6 | `app_video.c: power()` | system t3 |
| R7 | `mjpeg.c`、`jpeg_dec.c` 錯誤碼、`main.c: safe_stop()` | ref_compare（損壞輸入）、system t4–t7 |
| R8 | 只 include `platform/hal.h`；`k10/platformio.ini` | PC 執行、K10 建置成功 |
| R9 | `vhdl/pixpipe_top.vhd`、`pixpipe.c` 驅動、`jpeg_dec.c` 管線 | tb_pixpipe（5 組向量、延遲、重疊）、故障注入 |
| R10 | 全部靜態配置 | K10 RAM 19.8 %、`elf_ram.py` |
| CR1 | `app_slide.c`、`viewer.c`、`main.c`（3 張卡片） | CR1 c1–c6、`compare_logs.py` |

### 7.4 授權

原版 HoloCubic_AIO 為 GPL-3.0；本作品是根據其行為重新撰寫的衍生作品，依 GPL-3.0 釋出。TJpgDec（ChaN）只用在測試程式中作為參考，沒有放進產品程式碼。
