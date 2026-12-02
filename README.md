# OpenRide

开源自行车码表：固件、安卓 App、电路板和外壳全部公开。手机用高德或 OSM 算路、出底图，经 BLE 推给码表；码表负责定位、传感器、显示、光边、声音和记录，插电脑就是 U 盘，骑行数据直接给 agent 分析。

**官网：<https://pathgao.github.io/openride-site/>**（能在网页上试玩码表界面和光边，看 3D 模型）

<p>
<img src="firmware/sim/screenshots/31-light-turn-left.png" height="300" alt="左转：左肩光边闪烁，屏上是转向卡片">
<img src="firmware/sim/screenshots/32-light-shift-up.png" height="300" alt="换挡建议：两肩光边对称流动">
<img src="firmware/sim/screenshots/320x480/02-data-4.png" height="300" alt="3.5 寸屏的四格数据页">
<img src="firmware/sim/screenshots/320x480/24-map-osm-day.png" height="300" alt="3.5 寸屏的 OSM 矢量地图页">
<img src="docs/images/enclosure-v4-front.png" height="300" alt="外壳草案 v4 正视图：额头心情件，下巴烟灰光带，四个侧键">
</p>

上面的界面截图由 PC 模拟器跑真实的固件代码生成，外壳图是草案 v4 的正视平面图（还在打磨），屏上放的是模拟器截图。光边截图还是旧版（光边在屏幕上方），新外壳定稿后更新。

## 特点

- **骑行模型**：码表上实时算 W'bal、目标功率区间、按前方坡度的配速，以及换挡建议，全是确定性公式，离线可用。手机端另有「AI 教练」做个人化拟合和骑前骑后分析。
- **三区光边**：屏幕下方的下巴是一条烟灰色梯形光带，分左、中、右三区。转向时对应一侧闪，换挡建议是两侧对称流动，中区显示心率或功率区间的颜色，余光就能看到。斜面朝骑手、背对天空，正午也看得清。
- **心情件**：额头是一块可替换的装饰件，自己打印，接口和模板公开。
- **高德 + OSM**：国内用高德骑行导航和偏航重算，手机现场出底图推给码表；全球用 OSM，码表直接读公开的 Mapsforge 离线地图，自己渲染矢量图，车头朝上时文字也摆正。
- **数据给 agent**：存储焊死在板上，插电脑就是 U 盘，FIT 和 CSV 直接拷走，根目录带一份 `AGENTS.md`，任何 agent 读了就会分析。
- **插件**：手机上任何程序按公开协议都能往码表送数据格和提醒；码表端插件以后用 WASM 装载，开放全部固件接口，不做限制。
- **Next Stage**：配件联动开放协议（尾灯转向灯、刹车灯、来车预警、头盔灯）和把堵扩展件（震动、按键、转向灯），码表把骑行事件按公开规范发出去，欢迎社区一起做。

硬件：思澈 SF32LB57 模组（主控、PSRAM、Wi-Fi），2.8 寸和 3.5 寸两种半反半透屏共用一块主板（3.5 寸是主力），北斗 + GPS 双频定位（陶瓷贴片天线），BLE + ANT+ 传感器，扬声器，四个侧键，RGB LED 光边。

## 现在到哪了

还没有在真板子上跑过任何东西。

| 部分 | 状态 |
|---|---|
| 固件 | 核心库（协议、融合与隧道航位推算、记录、地图解码与渲染、骑行模型、光边引擎、ANT+ 解码等）有 PC 上的单元测试；界面在 PC 模拟器里跑，能回放手机录的骑行数据。设备镜像能编译，没上板 |
| 安卓 App | 录骑行数据、协议层、码表设置页、导航语音管线；没有开发板时连 debug 包里的演示码表 |
| 硬件 | 主板改用 SF32LB57 模组；屏倾向 ViewE 3.5 寸半反半透（带触控盖板），等厂家答复后定，定了再定板子尺寸和布线；GNSS 陶瓷贴片在选型；开发板 SF32LB57-DevKit-LCD 即将到手 |
| 外壳 | 草案：屏正装，额头心情件下放 GNSS 天线，下巴是光带，四个侧键，后盖带 Garmin 卡座和 USB-C 塞盖。外观还在打磨，没打样 |

计划和取舍见 [路线图](docs/ROADMAP.md)。

## 架构

```mermaid
flowchart LR
  subgraph phone["手机 App（安卓）"]
    amap["高德：骑行导航、偏航重算、出栅格底图"]
    osm["OSM：BRouter 算路、下载 Mapsforge 离线地图"]
    rec["录骑行数据、FIT 同步、AI 教练、插件"]
  end
  subgraph device["码表"]
    gnss["GNSS + IMU + 气压计<br>位置融合、隧道航位推算"]
    sens["BLE / ANT+ 传感器<br>心率、功率、速度踏频、雷达"]
    model["骑行模型"]
    ui["屏幕、三区光边、扬声器"]
    store["SD NAND：FIT、CSV、地图<br>插电脑当 U 盘"]
  end
  phone -- "BLE 公开协议：路线、转向、底图帧、语音、插件数据" --> device
  device -- "骑行事件" --> acc["配件：尾灯、把堵、第三方"]
  store -- "U 盘" --> pc["电脑 / agent"]
```

码表不算路：手机断开后，码表用自己的 GNSS 继续跟随最后一条路线。分工和数据流的细节见 [ARCHITECTURE.md](docs/ARCHITECTURE.md)。

## 文档

| 文档 | 讲什么 |
|---|---|
| [DEVELOPMENT.md](docs/DEVELOPMENT.md) | 搭开发环境、跑测试和模拟器、申请高德 Key、提交 PR |
| [ARCHITECTURE.md](docs/ARCHITECTURE.md) | 总体分工、数据流、仓库布局，以及全部文档的地图 |
| [ROADMAP.md](docs/ROADMAP.md) | 在做什么、计划做什么、明确不做什么 |
| [DESIGN.md](docs/DESIGN.md) | 定下来的产品决策和术语 |
| [design/ui.md](docs/design/ui.md)、[design/light.md](docs/design/light.md) | 码表界面和光边动画（提案） |
| [PROTOCOL.md](docs/PROTOCOL.md) | 手机和码表之间的 BLE 协议、配件联动事件 |
| [MAPFORMAT.md](docs/MAPFORMAT.md) | OSM 离线地图的解码和渲染 |
| [FIRMWARE.md](docs/FIRMWARE.md)、[ANDROID.md](docs/ANDROID.md) | 固件、安卓 App |
| [PROTOTYPE.md](docs/PROTOTYPE.md)、[BOM.md](docs/BOM.md) | 硬件设计、物料 |

## 参与

从 [DEVELOPMENT.md](docs/DEVELOPMENT.md) 开始：一条命令把工具链装进仓库里的 `.toolchain/`，然后就能跑测试、开模拟器。`main` 只接受 PR，一个 PR 一个主题；较大的功能方向先开 issue 讨论。规矩见 [CONTRIBUTING](.github/CONTRIBUTING.md)。

不用写代码也能帮忙：用安卓 App 录一段真实骑行（尤其是过隧道的）给固件算法回放，或者对界面、光边、外壳提意见。

许可证：软件 Apache-2.0，硬件 CERN-OHL-P（LICENSE 文件待加）。
