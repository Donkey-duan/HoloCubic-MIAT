# DONE

## 完成的部分

| 項目 | 狀態 | 證據 |
|---|---|---|
| 逆向工程（手勢、選單、相簿、影片、MJPEG、TJpgDec） | 完成 | REPORT.md 3.1／3.2（行為規格＋9 項原版缺陷） |
| 系統程式 `src/`（PC＋K10 共用，只用 `platform/hal.h`） | 完成 | `bash build.sh pc`、`bash build.sh k10` 都建置成功 |
| JPEG 解碼器（CPU：解析＋熵解碼），與 TJpgDec `jd_decomp()` 位元一致 | 完成 | `tests/results/ref_compare.txt`：19 117 筆輸入（18 611 筆損壞）0 不一致 |
| 加速器驅動（load／start／wait／read、ping-pong bank、自我測試） | 完成 | `src/pixpipe.c`；`golden_check` 1350/1350 MCU |
| VHDL 加速器 `pixpipe_top`（實體與埠照 ACCEL_SPEC） | 完成 | `tests/results/vhdl.txt`：8 685 MCU 0 不一致，延遲固定 161 clocks |
| 自寫測試平台與執行指令 | 完成 | `vhdl/tb_pixpipe.vhd`、`vhdl/run_tb.sh`、`vhdl/run_fault_check.sh`（5/5 植入錯誤被偵測） |
| 系統測試（PC 平台情境、損壞卡、空卡、感測器故障） | 完成 | `tests/results/system_test.txt`：45/45 通過 |
| R6 省電 | 完成 | 90 000 ms → 160、120 000 ms → 80、手勢 → 240（system t3） |
| R10 RAM | 完成 | K10 靜態 RAM 19.6 %（64 152 / 327 680 B），沒有 malloc、沒有 PSRAM |
| `build.sh`（PC、K10、測試、VHDL） | 完成 | `bash build.sh all` |
| REPORT.md（繁體中文，7 章） | 完成 | |

## 沒有完成／無法完成的部分

- **實機驗證**：依規定 K10 只建置、不燒錄。實際幀率、80/160 MHz 下的播放速度、`[CMP]` 量測輸出、K10 加速度計（含平台的 roll latch）與手勢門檻的實際手感，都沒有量測。
- **加速器沒有合成**：只做了 GHDL 行為模擬。單週期 8 點 IDCT 在 FPGA 上跑 100 MHz 可能時序不足，需要加管線級（延遲仍固定，但數字會變，例如 173）。
- **K10 上沒有實體加速器**：驅動的對象是和 VHDL 行為相同的軟體模型，所以 K10 上「熵解碼 ∥ 重建」只是程式順序上的管線；真正的並行只在 VHDL 重疊測試中證明。
- ~~`cmp_config.h` 的 `SLIDE_SWITCH_MS`（CR1）沒有需求敘述，所以沒有使用。~~ 已由下方的 CR1 使用。

## 已知問題與刻意的取捨

1. **沒有 EOI 的 JPEG 會少最後一個 MCU**：TJpgDec 每次預讀 16 位元，最後的 `FF D9` 是預讀的來源，所以參考實作本身就會在最後一個 MCU 回報 `JDR_INP`。本作品保持位元一致（顯示 224/225、記錄錯誤、繼續運作），不自行補 EOI，因為補 EOI 會讓截斷檔多出一段亂碼。
2. **持續左右傾斜會每 200 ms 連續切換**：這是原版行為（每筆取樣都是一個動作）；K10 平台層的 roll latch 會擋掉連發，PC 情境則照原版行為。
3. **與原版刻意不同的地方**（REPORT 3.2）：進入相簿立即顯示第一張（原版會跳過）；沒有阻塞式延遲；影片以 20 fps 節拍播放、落後時重新排程、不丟幀；離開影片時恢復 240 MHz；MJPEG 依語法切幀，超過 16 KB 的幀略過（原版是 10 000 B，而且會顯示舊緩衝區）。
4. **超過 240×240 的影像一律拒絕**（`JR_SIZE`，不輸出任何像素），不像原版是裁切後顯示。
5. **TJpgDec 的未定義狀態沒有複製**：SOF 區段長度不足時，TJpgDec 會讀到工作區殘留的資料；本作品讀到的是清為 0 的區段緩衝。只在惡意構造的檔案上可能出現差異，19 117 筆測試中沒有遇到。
6. **感測器執行期故障**：連續 25 次（5 s）讀取失敗才進入安全停止，單次失敗只當作「沒有動作」。
7. `cmp_config.h` 第 6 行的註解內含 `/*`，用 README 的 `-Wall -Wextra` 編譯會出現 `-Wcomment` 警告；該檔不能修改，`build.sh` 因此加上 `-Wno-comment`。不加這個選項也能正常建置。

## CR1

**需求**：第三個應用「投影片」：選單卡片 `menu_2.jpg`；依序顯示 `/slide/*.jpg`，每張 `SLIDE_SWITCH_MS`（5 s），循環播放；左右傾斜手動換張；後傾長按返回；相簿與影片行為不變；`hal.h` 不改。

**改了什麼**

| 檔案 | 變更 |
|---|---|
| `src/viewer.c`、`src/viewer.h`（新增） | 從 `app_album.c` 抽出的共用圖片瀏覽器：列目錄、串流解碼顯示、計時換張、左右換張、RETURN。設定欄位包括資料夾、間隔、frame 標籤、`keep_dir`（自動換張要不要跟隨手動方向） |
| `src/app_album.c` | 改成瀏覽器的一組設定（`/image`、`PIC_SWITCH_MS`、`keep_dir = 1`）；log 訊息與 frame 標籤都和原本相同 |
| `src/app_slide.c`（新增） | 投影片 = 瀏覽器的另一組設定（`/slide`、`SLIDE_SWITCH_MS`、`keep_dir = 0` 自動永遠往前、標籤 `slide`） |
| `src/apps.h`、`src/main.c` | app 表加入投影片（卡片 2）；選單 3 張循環；卡片標籤 `menu2`、黃色替代卡片；開機訊息列出投影片 |
| `tests/system_test.py` | t8 的選單左傾次數由 5＋3 改成 3＋3，不論 2 或 3 張卡片都會回到相簿（檢查內容不變） |
| `tests/system_test_cr1.py`、`tests/compare_logs.py`（新增）、`tests/results/baseline_before_cr1/`（新增） | CR1 測試與回歸比對 |
| `build.sh` | `test` 加上 CR1 測試與回歸比對 |
| `REPORT.md` | 新增 5.8 節，並更新架構圖、狀態圖、檔案表、RAM、結論、附件 |

`platform/`、`upstream/`、`data/`、`golden/` 都沒有修改。解碼器、加速器驅動與 VHDL 也都沒有改。

**怎麼驗證**（`bash build.sh all`，全部通過）

1. **新功能**：`tests/system_test_cr1.py` 在 `data/sd_cr1` 上執行 **27/27 通過**，結果在 `tests/results/system_test_cr1.txt`。驗證項目包括：選單卡片 2 和 TJpgDec 位元一致；投影片順序 `[0,1,2,3,0,1]`，間隔剛好 5000 ms；每張畫面和 TJpgDec 相同；左右換張後 5000 ms 才自動換，自動換張永遠往前，兩個方向都會循環；後傾返回；不改 CPU 頻率；壞檔、空檔、亂碼、缺卡片、沒有 `/slide` 都不會當機也不會卡住。
2. **相簿與影片不變**：CR1 前最後一次完整測試的事件紀錄存成基準。`tests/compare_logs.py` 用新程式重跑同樣的 8 個情境：**7 個逐筆完全相同**（共 3 747 個事件，含畫面雜湊、開檔、CPU 頻率與時間）。唯一不同的是 t8，原因是選單連續左傾 8 次，現在會停在第 3 張卡片；這是選單多一張卡片必然的結果，相簿與影片本身沒有變。結果在 `tests/results/regression_cr1.txt`。另外，t1、t2、t3 在 `data/sd_cr1` 上也和基準逐筆相同（CR1 c4）。
3. **其他回歸**：原本的系統測試 45/45、和 TJpgDec 比對 19 117 筆 0 不一致、golden 1350/1350、VHDL 8 685 MCU 與 5/5 故障注入，全部重新執行並通過。
4. **K10**：建置成功；靜態 RAM 19.8 %（65 000 B，比 CR1 前多 848 B）。

**CR1 的已知問題**

- K10 平台的內嵌媒體（`platform/k10/files_gen.c`，不能修改）沒有 `/slide/*` 與 `menu_2.jpg`。所以在板子上，選單第 3 張會是黃色替代卡片，進入投影片時會因為沒有檔案而留在選單。平台重新產生內嵌媒體後就能正常運作，程式不必修改。
- 選單從 2 張變成 3 張，所以從影片卡片左傾，現在會到投影片，而不是相簿。這是新增選單項目必然的結果；兩個 app 進入後的行為都沒有改變。
