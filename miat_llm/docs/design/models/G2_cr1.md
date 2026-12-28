# CR1 投影片：IDEF0 A2 的更新與 GRAFCET（`#ifdef CR1`）

變更請求（與 A 組同一份 `cmp/arm_a/task_cr1.md`）：選單第三張卡「投影片」，依序顯示 `/slide/*.jpg` 每張 5 s、播完從頭、左右傾斜手動換張、後傾長按返回；相簿與影片不變。

## 1. IDEF0：A2 管理應用

| 方塊 | 輸入 | 控制 | 輸出 | 機制 |
|---|---|---|---|---|
| A2 管理應用 | 手勢 `g_act` | 選單順序（**3** 個應用：相簿、影片、投影片） | 選定應用 `g_app`、模式 `g_mode` | G2 |
| A3 相簿 | `/image/*.jpg` | 自動換張 3 s | 待解碼 JPEG | G3 |
| **A3′ 投影片（新）** | `/slide/*.jpg` | 自動換張 `SLIDE_SWITCH_MS` = 5 s | 待解碼 JPEG | **G3（同一張 GRAFCET）** |
| A4 影片 | `/movie/*.mjpeg` | 20 fps | 待解碼 JPEG | G4 |

A3′ 和 A3 只差輸入（資料夾）與控制（間隔），機制相同：「等手勢或計時 → 選下一張 → 載入 → 交給 A5 解碼」的離散事件序列一模一樣。IDEF0 的做法是同一機制、不同 ICOM，所以不新增控制器。

## 2. GRAFCET

### G0（結構不變，條件的意義擴大）

| 轉移 | 來源 → 目標 | 條件 | 變更 |
|---|---|---|---|
| T2c | 2 → 3 | `x24 == 1 && c.app == 1 && c.pic == 1` | `c.pic` 由「相簿」改為「**影像應用**：相簿或投影片」 |
| T2d | 2 → 4 | `x24 == 1 && c.app == 1 && c.media == 1` | 不變 |

其餘轉移與步驟不變。

### G2（不變）

選單導覽 A21 以 `APP_NUM` 取模，3 個應用自動循環；選單卡由平台依 `g_app` 給 `/system/menu_2.jpg`。

### G3（不變，由 A3 與 A3′ 共用）

| 步驟 | 動作 | CR1 中的資料 |
|---|---|---|
| 31 | `checkSwitch()` A31 | 間隔取 `s_img_period`（相簿 3000 ms、投影片 5000 ms） |
| 32 | `selectNextImage()` A32 | 路徑取 `s_img_folder`（`/image` 或 `/slide`），位置取模，播完從頭 |
| 33 | `loadImage()` A33 | 不變 |

## 3. 合成

合成規則套在 G0、G2、G3 上得到的程式與基本版相同：`core/grafcet.c` 不需要改，也不得手改。變更只在資料路徑（動作與輸入取樣），全部包在 `#ifdef CR1`：

| 檔案 | 變更 |
|---|---|
| `core/miat_sys.h` | `AppId` 加 `APP_SLIDE = 2`，`APP_NUM = 3` |
| `core/datapath.c` | 應用名稱表加 "Slide"；`c.pic` 含投影片；A22 `appEnter` 依應用設定資料夾與間隔；A31 用 `s_img_period`；A32 用 `s_img_folder` |

## 4. 驗證

- `cmp/oracle/oracle.py "sh b_adapter/build_b.sh {exe} -DCR1" B ... --cr`：O11.1–11.5 投影片、O11.6 基本項目在 `sd_cr1` 上不退步、O1–O10 全部。
- `work/tools/check_baselines.sh`：沒有定義 `CR1` 的既有組態（sim_hw、sim_gift）輸出不變。
