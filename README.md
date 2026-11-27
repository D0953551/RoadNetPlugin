# CloneRoadNet

把 RoadNet Studio 的匯出檔導入 UE5.6：路面、標線、LOD1 建築，以及沿 waypoint 行駛的車流。

**版本 2.0.0**：只讀 RoadNet Studio **格式第 2 版**（F7 匯出的 `<name>.ue5.json` 總表 + base / building / drive / marking / facility 五層）。第 1 版格式（`*.surface.ue5.json`）已不支援，最後能讀 v1 的版本是 commit `72ed51a`。

> 目前正在逐層改成 v2：路基與標線已完成；建物、行車、號誌桿還是 v1 的寫法，改完前可能讀不到 v2 的新欄位。

- [安裝](#安裝)
- [一、路面與標線](#一路面與標線baseue5json--markingue5json)
- [二、行車](#二行車driveue5json)
- [三、建築](#三建築buildingue5json)
- [四、功能清單](#四功能清單)

---

## 安裝

1. 把整個資料夾放到 UE 專案的 `Plugins/CloneRoadNet`
2. 打開專案，UE 會自動編譯（也可以用 `Build.bat <Project>Editor Win64 Development -Project=<.uproject>`）
3. 依賴：`ProceduralMeshComponent`（UE 內建，外掛會自動啟用）

---

## 一、路面與標線（`*.base.ue5.json` + `*.marking.ue5.json`）

Actor：**RoadNetSurfaceImporter**（放在世界原點）

- **Base Json File** 選 `*.base.ue5.json`；**Marking Json File** 留空時自動找同一個資料夾的 `<project>.marking.ue5.json`
- 預設分類：`道路面` → Road、`Intersection` → Junction、`Pavement` / `人行道` → Pavement、`Sidewalk` → Sidewalk、
  `住商區 / 文教區 / 綠地公園 / 公共設施 / 其他分區 / 古蹟` → Zone（平面，用 Studio 的顏色）
- 標線：`lane` / `white_dash` 串成虛線，`parking_car` 畫成外框，其餘照線或面畫

| 步驟 | 按鈕 | 作用 |
|---|---|---|
| 1 | Load Json | 預覽所有多邊形與標線 |
| 2 | Create Editable Pieces | 產生可拖曳頂點的路面 / 標線 |
| 3 | Export Json | 路面寫回 base 檔、標線寫回 marking 檔（覆寫前各備份 `.bak`；Studio 再按 F7 會蓋掉） |
| 4 | Finalize To StaticMesh | 烘成 StaticMesh + StaticMeshActor |

預設材質放在 Plugin 的 Content：

| 材質 | 用途 |
|---|---|
| `/CloneRoadNet/Materials/Road/Asphalt1_Road` | Road、Junction |
| `/CloneRoadNet/Materials/Sidewalk/Sidewalk_Green` | Sidewalk、斑馬線綠底 |

> 貼圖來自 CARLA，CC-BY 授權，對外散佈時要註明出處。

舊的 Importer 若沒有新的預設值，按 **Reset Categories To Defaults**。

---

## 二、行車（`*.drive.ue5.json`）

Actor：**RoadNetTrafficManager**（和 Importer 放在同一個位置，也就是世界原點）

### 基本流程

1. **Drive Json File** 選 `*.drive.ue5.json`，按 **Load Json**
   - 資料會存在關卡裡，視窗會畫出 waypoint：
     藍色 = 車道、紫色 = 路口轉向（每個 waypoint 都有一個點）、綠點 = 入口、紅點 = 出口
   - 關卡裡的資料如果是舊版外掛讀的，Play 時會自動重讀 json 並在 Log 警告；按一次 Load Json 再存關卡即可
2. 按 **Play**（或 **Simulate**，可以直接在視窗點選車子）
   - 一開始 `NumVehicles` 台車（預設 5）隨機散在路網上
   - 車開到出口（紅點）就刪除，再從空著的入口（綠點）補一台
   - 路口號誌依固定週期切換，畫在停止線上（綠 / 黃 / 紅）
3. **微調 waypoint**（可選）
   - 按 **Create Editable Waypoints**：每條車道 / 路口轉向各產生一個 `RoadNetDrivePath`
     （Outliner：`RoadNet → RoadNetDrive_<Project> → Lanes / Turns`）
   - 可編輯的 path 是白線加白點（路口轉向是淺灰），浮在藍 / 紫線上方 60 cm，永遠顯示在最上層
   - 在視窗拖曳 spline 的點。只能移動，新增或刪除的點會被還原；高度固定為 json 的 Z
   - 資料會即時更新，按 Play 就是新的位置。`Pending Edits` 顯示已移動的點數
   - 按 **Export Json** 寫回（`location`、`yaw`、`s_cm`、`lanes[].length_cm`）。
     `Export Json File` 留空代表覆寫原檔，覆寫前會先備份 `.bak`
   - 重新 Load Json 會刪掉可編輯的 path，並捨棄還沒 Export 的修改

### 車流量（Traffic）

| 欄位 | 說明 |
|---|---|
| Num Vehicles | 固定車數（Use Time Of Day 關閉時使用） |
| Entries | 每個入口的生成權重（Load Json 時自動列出，0 = 不從這裡進來） |
| Use Time Of Day | 打開後依模擬時鐘使用 Vehicles Per Hour（0 到 23 點，整點之間內插） |
| Start Hour | 開始時間（8.5 = 08:30） |
| Time Scale | 模擬時間倍率（60 = 現實 1 秒等於模擬 1 分鐘，車子本身仍以真實速度行駛） |
| Clock / Target Vehicles | Play 時顯示目前的時間和目標車數 |
| Spawn Interval / Spawn Clearance | 兩台車生成的最短間隔（秒）／生成點附近要空出的距離（cm） |
| Stuck Timeout | 停住超過這麼多秒的車會被刪除（0 = 不刪） |
| Random Seed | 0 = 每次不同；固定數字可以重現同樣的車流 |

車數比目標多時不會刪車，等車從出口離開。

### 車子的行為

- 運動學移動：沿 waypoint 走，不用物理
- 分岔點隨機選直行、左轉或右轉
- 照 waypoint 的速限開，轉彎前會先減速
- IDM 跟車：和前車保持 `MinGap + TimeHeadway` 的距離
- 紅燈停；黃燈時，如果需要超過 `MaxDeceleration` 才停得住就直接通過
- 車頭過停止線之前都會一直看燈號（就算已經預約路口），燈號轉紅就放掉預約停下來
- 路口：最前面那台車在停止線前預約自己的轉向
  - 有衝突的轉向（交叉或匯入同一條車道）被別台車佔用時就先等（State = `Junction`）
  - 整台車離開轉向一個車長後才釋放預約
- 讓行（State = `Yield`）：衝突方向有優先權較高的車在 `YieldTime` 秒內會到路口，就先讓
  - 號誌路口：G（綠燈）優先於 g（綠燈但要讓行，例如允許左轉）
  - 無號誌路口：直行 > 右轉 > 左轉（轉彎車讓直行車，左轉讓右轉）
- 出口塞住（State = `Blocked`）：路口出口的第一個車長內有停住或很慢的車，就不進路口
- 已經越過停止線卻還不能走時（例如衝突），會以最大減速度停下，不會硬闖
- 停住超過 `StuckTimeout` 秒的車會被刪除（避免卡死）
- Tag：`RoadNet`、`RoadNet_<Project>`、`Vehicle`（之後給 Seg 分類使用）

| State | 意思 |
|---|---|
| Free | 自由行駛 |
| Follow | 跟著前車 |
| Red / Yellow | 停紅燈 / 黃燈 |
| Junction | 衝突的轉向有車在用，等待 |
| Yield | 讓優先權較高的車 |
| Blocked | 路口出口塞住，不進路口 |

### 控制架構（混合式）

- **TrafficManager 是「世界」**：生成和刪除車、選路線、號誌時間、找前車、管理路口預約
- **每台車有自己的「駕駛者」（`RoadNetDriver`）**：負責判斷要加速還是煞車、要不要預約路口

每一幀的流程：

1. Manager 替每台車整理感知資料（`Perception`）：
   車速、前方速限、前車距離和車速、下一個路口的燈號、到停止線的距離、
   是否排第一、路口是否被佔用、要讓的車幾秒後到、出口剩多少空間
2. 駕駛者讀取感知資料，回傳加速度、State、要預約或放掉路口
3. Manager 套用預約，並移動車子

**Drivers**（Driving 分類）是駕駛者的種類清單，每台新車依 `Weight` 複製其中一種：

- 預設只有一個 **Default Driver**（守規矩的駕駛者）
- `Speed Factor`、`Max Acceleration`、`Comfort / Max Deceleration`、`Min Gap`、`Time Headway`、
  `Yield Time`、`Reserve Distance` 都放在 Default Driver 裡面
- 想要一部分車開比較兇：再加一個 Default Driver，調整參數和 Weight
- 修改 Drivers 只影響之後新生成的車

Play / Simulate 時點選車子，可以在 Details 看到：

| 欄位 | 說明 |
|---|---|
| Driver | 這台車自己的駕駛者，參數可以即時修改，只影響這一台 |
| Perception | 這一幀它看到的資料（`Junction Ahead`、`Signal`、`Light`、`Stop Line Gap` ...） |

> 前方沒有路口時，`Junction Ahead` 不勾，`Light` 顯示的 Green 只是預設值。

**自訂駕駛者**：用 C++ 或 Blueprint 繼承 `RoadNetDriver`，覆寫 `Drive`。
Blueprint 可以呼叫 Vehicle 的 `SetDriver`，在執行中把某一台車換成別的駕駛者
（之後的違規車、CarSim 或外部控制的主角車，都從這裡接進來）。

### 紅綠燈（RoadNetSignalConsole + RoadNetTrafficLight）

燈號只有一個來源：**TrafficManager**（drive.json 的 `signals[]`）。車子和紅綠燈讀的都是它，所以一定同步。

**RoadNetSignalConsole**：匯入 `*.facility.ue5.json` 的號誌桿，並當作號誌控制台（放在世界原點）

1. **Facility Json File** 選 `*.facility.ue5.json`，按 **Load Json**
   - 讀進每支桿子的位置、朝向、號誌 id、approach 和燈頭數量
   - Output Log 會列出沒有 approach 的桿子，這些要在生成後手動填 Movement
2. 先在 TrafficManager 按 Load Json（drive.json），再按 **Generate Traffic Lights**
   - 每支桿子生成一個 RoadNetTrafficLight，放在 `RoadNet → RoadNet_<Project>_Signals → <號誌>`
   - 懸臂燈頭朝 json 的 `yaw`；桿子都立在車道右側，懸臂自動垂直伸過最近的車道
   - 只生成懸臂燈頭，不生成近燈（桿上燈頭）；需要時可以在單支燈的 Details 勾選 `Near Head` 手動加上
   - 外型用 Generate 分類的設定（桿高 600、懸臂 400、懸臂高 550）
3. **Control** 是控制台，每個路口一列（Play 或 Simulate 時修改就會立刻生效）：

| Mode | 作用 |
|---|---|
| Program | 照 drive.json 的固定週期跑 |
| HoldPhase | 停在 `Phase` 指定的時相（**Log Signal Phases** 會列出每個時相的燈號） |
| AllRed | 全部紅燈 |
| FlashYellow | 閃黃燈；車子當作「綠燈但要讓行」 |

- **Reset All To Program**：所有路口回到 Program
- Blueprint：Console 的 `SetJunctionMode(Signal, Mode, Phase)`，或 TrafficManager 的 `SetSignalMode`、`GetSignalLight`、`GetSignalMode`

**RoadNetTrafficLight**：通用三燈式紅綠燈，用 UE 內建的基本形狀組成，不需要額外資產

- 懸臂方向是 `Arm Yaw`（相對於 Actor，90 = +Y）；懸臂燈頭的長邊沿著懸臂，燈面朝懸臂兩個法線中較接近 Actor **+X** 的那一個，可以放 1 或 2 組，每盞燈上方各有一片遮陽板
- 近燈（選用，預設關閉）在桿子上，是直式燈箱，最上方只有一片遮陽板（鴨舌帽）；`Near Head Yaw` 是相對於 Actor 的方向
- 每個燈頭前後兩面都有燈（顯示相同燈號）
- 燈序：橫式從觀看者的角度由左到右為紅、黃、綠；直式由上而下為紅、黃、綠

| 欄位 | 說明 |
|---|---|
| Source | `Manual` = 用 Long Light / Near Light 手動切換；`Signal` = Play 時跟著 TrafficManager |
| Long Light / Near Light / Blink | 懸臂燈頭 / 近燈的燈號，以及是否閃爍 |
| Signal Id / Long Movements / Near Movements | 號誌 id 和每個燈頭代表的 Movement；有多個時取最寬鬆的燈號（G > g > y > r）。Near Movements 留空 = 和懸臂相同 |
| Log Signal Movements | 在 Output Log 列出所有號誌的 Movement |
| Pole Height、Arm Length、Arm Height、Long Head Count、Near Head ... | 外型尺寸（cm），手動放置的預設是 600 / 400 / 550，沒有近燈 |
| Lamp Material | 燈的材質（需要 `Color` 向量參數，接到 Emissive 就會發光）；留空用 BasicShapeMaterial |

Blueprint：`SetLight`、`SetHeadLights`、`GetLight`、事件 `OnLightChanged`。
Tag：`RoadNet`、`RoadNet_<Project>`、`TrafficLight`、號誌 id、桿子 id。

### 車的模型（Vehicle）

- **Vehicle Types**：車型清單，每台新車依 Weight 隨機挑一種
  - 預設 11 台 CARLA 車（Tesla、Prius、Audi A2、Citroen C3、Mini、Micra、Lincoln、BMW、Mercedes、Leon、e-tron）
  - 車頭朝 +X；位置、高度或方向不對時，調整該車型的 `MeshOffset`
- **Paint Colors**：車身顏色（重複放同一個顏色代表比較常見），車型的 `bRandomColor` 打開才會換色
  - 換色的材質槽：材質名稱包含 `Paint Slot Keywords`（Exterior、BodyW）
  - 設定的參數：`Paint Parameter Names`（Base Color、BaseColor、Color、Tint）
- **Reset Vehicle Defaults**：還原預設車型和顏色
- 輪子：SkeletalMesh 名稱包含 `wheel` 的骨頭會依車速轉動，名稱包含 `front` 的會依轉彎角度轉向
  （顯示用 PoseableMesh，碰撞用依模型大小產生的 Box，只擋射線，不模擬物理）
- 跟車距離使用每台車自己的模型長度

---

## 三、建築（`*.building.ue5.json`）

Actor：**RoadNetBuildingImporter**（和其他 Importer 一樣放在世界原點）

LOD1 建築：把 footprint 往上擠出 `height_cm`，平屋頂。高度來自 LiDAR，沒有 LiDAR 的用樓層數 × 3 m。

| 步驟 | 按鈕 / 欄位 | 作用 |
|---|---|---|
| 1 | Building Json File → **Load Json** | 預覽所有建築，每個群一種顏色 |
| 2 | **Groups** | 列出所有群（棟數、偏移），取消勾選 `Enabled` 的群不預覽也不生成；**Enable / Disable All Groups** 一次全開或全關 |
| 3 | **Generate Buildings** | 烘成 StaticMesh + StaticMeshActor（取代之前生成的建築），預覽自動關閉 |
| - | **Clear Generated Actors** | 刪除這個專案生成的建築 Actor（資產保留） |

| 欄位 | 說明 |
|---|---|
| Unit | `Group` = 每個群一個 Mesh（預設）；`Building` = 每棟一個 Mesh，放在群的 Actor 底下 |
| Height Scale | 高度倍率（1 = 原始高度） |
| Wall / Roof Material | 牆面 / 屋頂材質；留空就用 `MI_Building_Wall` / `MI_Building_Roof`（依 Wall / Roof Color 產生一次，之後不覆寫） |
| Collision | 是否產生碰撞（complex as simple） |
| Output Path | 資產放在 `<Output Path>/<Project>/Building/SM_Building_<群或棟>` |

- Outliner：`RoadNet → RoadNet_<Project>_Building → Building_<群>`
- Tag：`RoadNet`、`RoadNet_<Project>`、`Building`、群 id（Unit = Building 時再加棟 id）
- Mesh 名稱以 `SM_Building_` 開頭，給 Seg 依名稱分類
- 路面 Importer 的 Clear / Create 不會刪到建築

---

## 四、功能清單

### 行車

- [ ] 換車道（waypoint 的 left / right、lane_change），包含超車、為了轉彎先切到正確車道
- [ ] 物理車：之後接 CarSim（行為邏輯和「車怎麼動」要保持分開，只替換移動那一層）
- [x] 輪子轉動、轉向輪擺動（PoseableMesh 直接轉骨頭，不需要 Anim BP）
- [ ] 車燈：煞車燈、方向燈
- [x] 多種車型隨機（車型清單、顏色隨機）
- [x] 依時段調整車流量（尖峰 / 離峰），每個入口設定生成機率
- [x] 讓行：號誌 G > g；無號誌 直行 > 右轉 > 左轉
- [ ] 更完整的路權（priority junction 的主、次幹道，需要 drive.json 提供道路等級）
- [x] 路口出口車道塞住時不進路口（避免卡在路口中間）
- [x] 紅綠燈模型（通用三燈式、雙面燈、遮陽板），可手動切換或跟 drive.json 號誌同步
- [x] 從 facility.json 自動擺放紅綠燈（只生成懸臂燈頭），號誌控制台（Program / HoldPhase / AllRed / FlashYellow）
- [ ] 行人燈、倒數計時器、箭頭燈、號誌控制箱模型
- [ ] 沒有 approach 的桿子（P010504009524、P010504010006）補上 Movement
- [x] 在 UE 裡微調 waypoint，再寫回 drive.json（只能移動，不能新增或刪除）
- [ ] 指定路線或錄製軌跡（給資料集的重播使用）
- [ ] 行人與斑馬線互動
- [x] 混合式控制：Manager 是世界，每台車有自己的駕駛者（RoadNetDriver），可以抽換
- [ ] 危險場景：違規駕駛者（闖紅燈機率、跟車距離、超速），以及行人違規穿越
- [ ] 除錯顯示：車頂顯示 State / 燈號、闖紅燈紀錄

### 建築

- [x] LOD1 建築（footprint 擠出高度），以群為單位生成，可選每棟一個 Mesh
- [ ] 地形高度（目前地面固定 z = 0）
- [ ] 外牆 / 屋頂貼圖、窗戶（LOD2）

### 分割 / 資料集

- [ ] 自訂的 CloneSegCapture（依 Tag 分類，其中包含 Vehicle）

### 路面 / 標線

- [ ] Details 分類只顯示一次（`RoadNet|X` 會重複出現）
- [ ] 其他小細節的調整
