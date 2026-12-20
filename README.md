# OpenRide

OpenRide 是一款开发中的自行车码表。手机用高德或 OSM 算路，经 BLE 发送路线与底图。码表负责定位、连接传感器、显示导航和记录骑行数据。

![顶部梯形光边、导航页、地图与背面卡座](docs/images/openride-v3.png)

[ESP-S31 主板移交](hardware/mainboard/README.md) · [嘉立创 EDA 评审工程](hardware/mainboard/easyeda) · [十二灯位置](docs/images/led-coverage.png) · [双面预布局](hardware/mainboard/layout/preview.html)

**硬件重设计 · 2026-12-20**　图中是本分支的 CAD 草案与 480 × 800 模拟器画面。右肩橙色表示右转，底部斜面上的橙色主键用于开始或确认，USB-C 位于背面右下角，模型未打样。外形依据为[原手绘稿](docs/design/enclosure-sketch-user.webp)。[体验网站](https://pathgao.github.io/openride-site/)展示上一代交互。

![顶部光边熄灭与右转提示](docs/images/light-states.png)

左图为熄灯状态，右图为右转示意。顶部整块烟灰梯形灯罩围住小心情件，点亮时仅沿边缘显示窄光带。日间可见性待样机验证。

## 产品设计

- **骑行模型**：码表上实时算 W'bal、目标功率区间、按前方坡度的配速，以及换挡建议，全是确定性公式，离线可用。手机端计划增加「AI 教练」做个性化拟合和骑前骑后分析。
- **顶部光边**：光带分左、中、右三区。转向亮对应侧，中区显示心率或功率区间。
- **高德 + OSM**：国内用高德骑行导航和偏航重算，手机现场出底图推给码表；全球用 OSM，码表直接读公开的 Mapsforge 离线地图，自己渲染矢量图，车头朝上时文字也摆正。
- **数据给 agent**：存储焊死在板上，插电脑就是 U 盘，FIT 和 CSV 直接拷走，根目录带一份 `AGENTS.md`，任何 agent 读了就会分析。
- **插件**：手机上任何程序按公开协议都能往码表送数据格和提醒；码表端插件以后用 WASM 装载，开放全部固件接口，不做限制。
- **Next Stage**：配件联动开放协议（尾灯转向灯、刹车灯、来车预警、头盔灯）和把堵扩展件（震动、按键、转向灯），码表把骑行事件按公开规范发出去，欢迎社区一起做。

硬件目标为直贴主控芯片、3.5 寸全贴合触控 LCD、双频定位、BLE 和 ANT+。导航约 20 小时，整机物料低于 400 元，两项均待验证。当前百台混合估算超过目标，缺价项和测算条件见[物料表](docs/BOM.md)。

## 现在到哪了

本分支**不能下单生产**。嘉立创 EDA 工程仅供[离线评审](hardware/mainboard/README.md#嘉立创-eda-专业版评审)。先看[主板进度](hardware/README.md)、[物料及功耗](docs/BOM.md)和[外壳与验证方法](docs/ARCHITECTURE.md#码表硬件)。

| 部分 | 状态 |
|---|---|
| 固件 | 核心库（协议、融合与隧道航位推算、记录、地图解码与渲染、骑行模型、光边引擎、ANT+ 解码等）有 PC 上的单元测试；界面在 PC 模拟器里跑，能回放手机录的骑行数据。已有思澈设备移植层。[S31 板级自检](docs/PROTOTYPE.md#esp32-s31-板级自检)已交叉编译，尚未移植整机固件 |
| 安卓 App | 录骑行数据、协议层、码表设置页、导航语音管线；没有开发板时连 debug 包里的演示码表 |
| 主板 | [新主板](hardware/mainboard/)使用 ESP32-S31 裸芯片和并行 RGB 显示接口，仍需核实屏幕排线、射频、供电及布线 |
| 外壳 | [可重建的机械模型](hardware/enclosure/enclosure.py)与主板共用定位数据，尚未验证密封、装配和光学效果 |

计划和取舍见 [路线图](docs/ROADMAP.md)。

## 目标架构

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

要先自己装的只有 Git（Windows 用 Git for Windows，它的 Git Bash 跑所有脚本）。改界面字体再加 Node.js，装 KiCad 时再加 7-Zip。其余由 `bash Tools/setup.sh <部分>` 下载进仓库里的 `.toolchain/`，按要做的事挑：

| 要做的事 | 部分 | 装什么 |
|---|---|---|
| 固件核心单元测试 | `host` | uv、clang（LLVM-MinGW）、CMake、Ninja、nanopb、Python |
| PC 模拟器、截图、回放 | `host sim` | 再加 SDL2、LVGL、测试地图 |
| 安卓 App | `android` | JDK 17、Android SDK |
| 主板工程审阅 | `hw` | KiCad 9、Freerouting |
| 外壳建模与装配检查 | `cad` | Python 3.12、CadQuery |
| 改界面文字后重做字库 | `fonts` | lv_font_conv、字体 |
| 思澈固件回归 | `sifli` | SiFli SDK、arm-none-eabi-gcc、SCons、sftool（几个 GB） |

细节从 [DEVELOPMENT.md](docs/DEVELOPMENT.md) 开始。`main` 只接受 PR，一个 PR 一个主题；较大的功能方向先开 issue 讨论。规矩见 [CONTRIBUTING](.github/CONTRIBUTING.md)。

不用写代码也能帮忙：用安卓 App 录一段真实骑行（尤其是过隧道的）给固件算法回放，或者对界面、光边、外壳提意见。

许可证：[PolyForm Noncommercial 1.0.0](LICENSE.md)，覆盖固件、App、电路板和外壳在内的全部文件。个人、学习、研究和公益用途免费；商业使用需另行取得授权，联系 PathGao。
