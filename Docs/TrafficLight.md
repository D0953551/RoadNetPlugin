# 紅綠燈：目前設計與匯入資料規格

> 對象：CloneRoadNet Plugin 的使用者，以及 RoadNet Studio 匯出端（facility / drive json）的維護者。
> 狀態：2026-11-18，Map20261104（逢甲周邊 J1、J2、J10、J14，共 14 支號誌桿）。

---

## 一、目前的設計

### 1. 三個 Actor 的分工

| Actor | 負責 | 資料來源 |
|---|---|---|
| `RoadNetTrafficManager` | **燈號的唯一真相**：時制、時相、目前模式，車流也看它 | `*.drive.ue5.json` 的 `signals[]` |
| `RoadNetSignalConsole` | 匯入號誌桿 → 生成紅綠燈；同時是各路口的**控制台**（切模式） | `*.facility.ue5.json` 的 `signal_poles[]` |
| `RoadNetTrafficLight` | 單支紅綠燈：外型、亮燈。Signal 模式下每幀向 Manager 查燈號 | 由 Console 生成，或手動放置 |

資料流：

```
facility.json ──Load Json──▶ SignalConsole ──Generate──▶ TrafficLight × N
                                   │ SetSignalMode            │ GetSignalLight（每幀）
drive.json ──Load Json──▶ TrafficManager ◀──────────────────────┘
                                   └──▶ 車輛（同一套燈號）
```

時制只存在 drive.json。facility.json 只負責「桿子在哪、燈頭長什麼樣、看哪些 movement」。

### 2. 控制模式（每個路口一個）

| 模式 | 車輛 | 燈 |
|---|---|---|
| `Program` | 依 drive.json 時制 | 依時制 |
| `HoldPhase` | 停在指定的 Phase | 同左 |
| `AllRed` | 全部停 | 全紅 |
| `FlashYellow` | 減速通過（GreenYield） | 黃燈閃爍 |

可在 Console 的 **Junctions** 陣列直接改，或從 Blueprint 呼叫 `SetJunctionMode(Signal, Mode, Phase)`。`ResetAllToProgram` 會把所有路口恢復為依時制運作。

### 3. 一個燈頭顯示哪個燈

一個燈頭對應多個 movement（例如 `-E28>-E1`、`-E28>E27`、`-E28>E5`）。燈頭顯示其中**最寬鬆**的燈：`G > g > y > r`。只要有一個方向可以走，就顯示綠燈。

> 這是三色燈、沒有箭頭時的簡化做法。要分開顯示箭頭燈，需要每個燈頭有明確的 movement 清單（見第二章）。

### 4. 外型（全部用引擎基本形狀，不需要額外素材）

| 部件 | 預設 | 說明 |
|---|---|---|
| 桿 | 高 600 cm | 底座、灰色桿身、底部 8 段黃黑警示環 |
| 懸臂 | 長 400 cm、高 550 cm | 方向由 `ArmYaw` 決定（相對於 Actor） |
| 遠燈（長臂燈） | 1–2 個，水平排列 | 掛在懸臂下方，**長邊沿著懸臂**；每顆燈各有一個鴨舌帽 |
| 近燈（桿上燈） | **生成時不建立**；手動勾選 `Near Head` 才有，垂直排列，高 500 cm | 燈箱直立，**頂端只有一個帽子**；方向由 `NearHeadYaw` 決定 |
| 雙面 | 所有燈頭 | 前後兩面亮同一個燈；水平排列時紅燈在觀看者左側，垂直排列時在最上方 |

燈的材質可以換（`LampMaterial`，需要一個名為 `Color` 的向量參數）。亮度、紅黃綠顏色、閃爍週期都在 **RoadNet|Look**。

### 5. 生成時怎麼推算方向（`Generate Traffic Lights`）

facility.json 只提供桿位和一個 `yaw`，其餘方向都由程式推算：

1. **Actor 朝向** = json `yaw`（遠燈原本應該面對的方向）。
2. **懸臂方向**：前提是號誌桿都立在車道的**右側**。程式找離桿最近、不在路口內的 waypoint，懸臂朝這條車道的垂直方向、往車道那一側伸出。
3. **遠燈**：燈箱沿懸臂擺放，燈面朝懸臂的兩個法線方向中、比較接近 json `yaw` 的那一個。顯示 `approach.movements` 的燈號。
4. **近燈：不生成**（2026-11-18 決定）。原本會自動推算方向，但準確度不足，已移除。需要時在單支燈的 Details 勾選 `Near Head`，再手動設定 `NearHeadYaw` / `NearMovements`。
5. 桿高、懸臂長度和高度一律使用 Console 上的設定，**不讀** json 的 `pole_height_cm`。
6. 場景階層：`RoadNet_<Project>_Signals → <Signal> → Signal_<PoleId>`，並加上 `RoadNet`、`TrafficLight`、號誌 id、桿 id 的 Tag。

> Console 要放在原點 (0,0,0)。桿位是相對於 Console 的座標。

### 6. 目前讀取／忽略的 facility 欄位

| 欄位 | 用途 |
|---|---|
| `id`、`position_cm`、`yaw`、`signal`、`roads` | 有用到 |
| `approach.sumo_edge`、`approach.movements` | 有用到（遠燈燈號） |
| `heads[]`（`slot`、`type`、`count`） | 只計算 `vehicle` 的數量：`long` 決定遠燈個數（最多 2 個）；`near` **忽略**（不生成近燈） |
| `heads[].layout` | **忽略**：遠燈固定水平，近燈固定垂直 |
| `type: pedestrian`、`countdown`、`arrows` | **尚未實作** |
| `pole_height_cm`、`material`、`light_kind`、`flash` | **忽略** |
| `controllers[]` | **尚未實作**（控制箱模型） |

### 7. 已知問題

| # | 問題 | 影響 | 目前處理 |
|---|---|---|---|
| 1 | P010504009524（J10）、P010504010006（J1）沒有 `approach` | 遠燈沒有 movement，無法跟上號誌 | 會生成，但遠燈不會隨號誌變化；之後再處理 |
| 2 | J1 在 facility 標示為**閃光號誌**（`flash: true`），但 drive.json 是 `fixed_time` | 兩份資料互相矛盾 | 依 drive.json |
| 3 | 懸臂由「最近車道」推算，和 json `yaw` 最多差約 55°（009509、009525、010005、009523、009507） | 燈面方向可能偏離來車 | 待在 UE 中確認；必要時改用 approach 自己的車道來算 |
| 4 | `approach` 都是自動推算（`src: auto`），有幾支 `heading_diff_deg` 達 40–54° | 可能對到錯的進入方向 | 沒有處理 |
| 5 | 近燈方向原本靠程式推算 | 可能和現場不同 | 已改為不生成近燈；需要時手動加 |
| 6 | `heads` 的代碼（H、PP、2H&P）是推測解讀，並非官方定義 | 燈頭數量可能有誤 | 沒有處理 |

---

## 二、下次匯入建議的資料規格

原則：**能明寫的就不要讓 UE 端去猜**。目前許多方向是 UE 端用幾何推算的，資料一變就可能算錯。匯出端把以下欄位明確寫出來，UE 端只負責照著擺放。

### 1. 共通（兩份 json 都一樣，維持現狀即可）

- `format`、`format_version`、`project`、`units`（cm / deg / s）。
- `coordinates`：UE5 左手座標系，X 為東、Y 為南、Z 向上，原點為地圖影像左下角。
- **id 必須跨檔案一致**：facility 的 `signal` 必須等於 drive 的 `signals[].id`；`sumo_edge`、movement（`<from edge>><to edge>`）也必須是 drive.json 中確實存在的值。
- 匯出時先自我檢查，有對不上的 id 就印出警告（見第 5 點）。

### 2. `signal_poles[]`：每支桿

| 欄位 | 必填 | 型別 | 說明 |
|---|---|---|---|
| `id` | ✔ | string | 唯一 |
| `signal` | ✔ | string | drive.json `signals[].id`；沒有號誌則填 `null` |
| `junction` | ✔ | string | 路口 id |
| `position_cm` | ✔ | [x, y, z] | 桿底位置（已套用 offset）；**z 為實際地面高度**，不要全部填 0 |
| `side` | 建議 | `"right"` / `"left"` / `"median"` | 立在車道的哪一側。目前假設全部在右側 |
| `lane` | 建議 | string | 桿子旁邊那條車道的 id（drive.json `lanes[].id`），讓 UE 端不必用「最近的 waypoint」去猜 |
| `pole_height_cm` | ✔ | number | 實測值；UE 端會改成讀這個欄位 |
| `arm` | 有懸臂時必填 | object | 見下表 |
| `heads[]` | ✔ | array | 每個燈頭一筆，見第 3 點 |
| `controller` | 選填 | string | 控制箱 id |
| `source_id`、`name`、`roads` | 選填 | string | 參考用 |

`arm` 物件：

| 欄位 | 說明 |
|---|---|
| `yaw` | 懸臂伸出的**世界** yaw（UE 度數：0 = 東，90 = 南） |
| `length_cm` | 懸臂長度 |
| `height_cm` | 懸臂離地高度 |

### 3. `heads[]`：每個燈頭

目前一個 `slot` 共用一組 movement，方向也是推算出來的。建議改成**每個燈頭各自寫清楚**：

| 欄位 | 必填 | 說明 |
|---|---|---|
| `id` | ✔ | 例如 `P010504008952-L1` |
| `mount` | ✔ | `"arm"`（懸臂下）或 `"pole"`（桿上） |
| `offset_cm` | ✔ | 懸臂：沿懸臂從桿中心算起的距離；桿上：離地高度 |
| `yaw` | ✔ | 燈面朝向的**世界** yaw（面向來車） |
| `type` | ✔ | `"vehicle"` / `"pedestrian"` |
| `layout` | ✔ | `"horizontal"` / `"vertical"` |
| `lamps` | ✔ | 由上到下（或由左到右）排列的燈，例如 `["red","yellow","green"]`、`["red","yellow","green","arrow_left","arrow_straight","arrow_right"]` |
| `movements` | 車輛燈必填 | 這個燈頭顯示的 movement；有箭頭時改用 `lamp_movements` |
| `lamp_movements` | 有箭頭時必填 | 每顆箭頭燈對應的 movement，例如 `{"arrow_left": ["-E28>E27"]}` |
| `crossing` | 行人燈必填 | 對應的行人穿越道 id（drive.json 也需要有行人時相） |
| `countdown` | 選填 | `true` / `false`：是否有倒數計時器 |
| `double_sided` | 選填 | 預設 `true` |
| `src` | 建議 | `"survey"`（實測）/ `"manual"`（手動）/ `"auto"`（推算）。UE 端可依此決定要不要信任，或標示出來 |

> 每個燈頭都有自己的 `yaw` 和 `movements` 之後，UE 端就能依資料生成近燈（不必推算方向），也不需要整支桿共用一個 `approach`。

### 4. drive.json `signals[]`

- 一個路口的**運作模式只寫在這裡**：`type` 可以是 `"fixed_time"`、`"actuated"`、`"flash_yellow"`、`"flash_red"`、`"off"`。facility 不再寫 `flash` / `light_kind`，避免像 J1 那樣互相矛盾。
- 如果是分時段時制（尖峰／離峰／夜間閃光），加上 `plans[]: { from: "07:00", to: "09:00", stages / phases }`。
- 行人時相：`phases[].lights` 也要包含行人穿越道（例如 `"crossing:C12": "G"`），行人燈和倒數才有資料來源。
- 保留現在的 `movements`、`stages`、`phases`、`offset_s`、`cycle_s`、`yellow_s`、`all_red_s`。

### 5. 匯出端自我檢查清單

匯出時逐項檢查，任何一項失敗都印出警告，或把警告寫進 json 的 `warnings[]`：

- [ ] 每支桿的 `signal` 都存在於 drive.json `signals[]`
- [ ] 每個車輛燈頭的 `movements` 都不是空的，而且全部屬於該 signal 的 `movements`
- [ ] 每個 signal 的每個 movement 至少被一個燈頭顯示
- [ ] `heads[].yaw` 和其 movement 的來車方向相差小於 30°（大於 30° 列出來人工確認）
- [ ] `arm.yaw` 和 `lane` 的方向約略垂直（差 90° ± 20°）
- [ ] `position_cm.z` 不是全 0（有地形資料時）
- [ ] `src: "auto"` 的欄位數量統計（讓人知道有多少是推算值）

### 6. 範例

```json
{
  "id": "P010504008952",
  "signal": "J2",
  "junction": "J2",
  "position_cm": [5705.9, -2581.7, 12.0],
  "side": "right",
  "lane": "-E28_0",
  "pole_height_cm": 600,
  "arm": { "yaw": 88.3, "length_cm": 400, "height_cm": 550 },
  "heads": [
    {
      "id": "P010504008952-L1", "mount": "arm", "offset_cm": 330, "yaw": 163.6,
      "type": "vehicle", "layout": "horizontal", "lamps": ["red", "yellow", "green"],
      "movements": ["-E28>-E1", "-E28>E27", "-E28>E5"], "src": "survey"
    },
    {
      "id": "P010504008952-N1", "mount": "pole", "offset_cm": 500, "yaw": 72.0,
      "type": "vehicle", "layout": "vertical", "lamps": ["red", "yellow", "green"],
      "movements": ["E1>E28", "E1>-E1"], "src": "manual"
    },
    {
      "id": "P010504008952-P1", "mount": "pole", "offset_cm": 260, "yaw": -106.4,
      "type": "pedestrian", "layout": "vertical", "lamps": ["red_man", "green_man"],
      "crossing": "C_J2_N", "countdown": true, "src": "survey"
    }
  ],
  "controller": "C010596002801",
  "roads": "福星路&逢甲路"
}
```

> 範例中 `arm.yaw`、近燈和行人燈的 `yaw` / `movements`、`crossing` 都是示意值，不是實際資料。

### 7. 相容性

UE 端會繼續支援目前的 `format_version: 1`（缺少的欄位照現在的方式推算）。新規格請把 `format_version` 升為 `2`。v2 中有寫的欄位優先使用，沒寫的才退回推算。
