# 架构

硬件重设计分支基于 38c76fa。新设计从「码表硬件」进入。保留思澈固件移植层供回归。[旧板、转接板与工装](https://github.com/PathGao/openride/tree/38c76fa/hardware)仅作历史参考。

## 分工

```
手机 App（安卓，ANDROID.md）
  地图后端（二选一，都按同一协议输出）
    高德：导航 SDK 算路 + 偏航重算，地图 SDK 出栅格图（GCJ-02 只在手机内部，进出链路都是 WGS-84）
    OSM：BRouter 离线算路，MapLibre 浏览；下载公开的 Mapsforge 离线地图（.map）下发给码表
  输出：路线折线、转向提示、栅格底图帧、矢量地图包、插件数据格和提醒、导航语音片段（高德导航 SDK 给播报文字 → 手机 TTS → 压缩短音频）
  另有：手机录骑行数据（给固件算法回放）、FIT 下载与同步、官方插件「骑行模型」（码表端实时）与「AI 教练」（手机端）
        │ BLE（公开协议，PROTOCOL.md）
码表（设备实现见 FIRMWARE.md，S31 尚未移植）
  GNSS（北斗 + GPS，双频）+ IMU + 速度传感器 → 位置融合（隧道内航位推算）
  传感器：BLE 和 ANT+ 的心率、功率、速度踏频、雷达，都经 nRF54L 传感器中心（SENSOR-HUB.md）；电子变速第二批
  骑行模型（码表端实时，确定性公式）：W'bal、目标功率区间、按前方坡度配速、换挡建议
  输出：屏幕、三区光边（12 颗 RGB LED）、扬声器（语音片段和预录提示音）
  显示：旋转和平移底图，叠加路线、箭头、数据格。思澈的 ePicasso 加速路径不能直接用于 S31。
  配件联动：把转向、偏航、来车、刹车、训练区间等事件广播给手机、尾灯、把堵和第三方设备（PROTOCOL §13.14）
  OSM 矢量地图在码表上自己渲染（MAPFORMAT.md）
  记录：FIT + CSV，存焊死的 SD NAND，插电脑当 U 盘导出
```

码表不算路。手机断开后，码表继续用自己的 GNSS 跟随最后一条路线：高德模式在最后一帧底图上平移，骑出图的范围后只显示路线和箭头；OSM 模式照常用数据盘上的矢量地图渲染。

## 码表硬件

- [主板设计](../hardware/mainboard/)以 ESP32-S31NRV16 直贴为候选，保留独立传感器中心。按[乐鑫接口表](https://docs.espressif.com/projects/esp-iot-solution/en/latest/display/lcd/lcd_development_guide.html)采用并行 RGB，不能把仅支持 MIPI DSI 的屏直接接到 S31。显示目标与电池选择原则见 [DESIGN](DESIGN.md)，物料状态见 [BOM](BOM.md)。
- [机械坐标](../hardware/mainboard/mechanical.json)由主板与外壳共读。从正面看，以机身顶边中心为原点，向右、向下为正，单位 mm。CAD 内部转换为 Y 向上，后盖外表面 Z=0，正面为正。板框圆角、装配公差及各器件实体需在选型后复核。
- [模型](../hardware/enclosure/enclosure.py)为尺寸研究。裸电芯、显示总成、天线、灯珠、板体、侧键与 USB 插入空间均用包络体。主体 59 × 128 × 21.2 mm，不计侧键和卡座。盖板两侧外壳名义各 2 mm，显示区到机身边各 6.82 mm。左右各两键，橙色主键在底部斜面，USB-C 在背面右下角。需复核插头净空、密封与按键传力。顶部光边和屏幕截图仅示意出光和界面。
- 后盖未做固定与密封，未建电池保护板、引线、排线折弯、导光路径、背光器件实体、喇叭及所有板上器件。不要据此开模或投板。需要复核电池膨胀、射频净空、插头可达性和装配顺序。

[外壳脚本](../hardware/enclosure/enclosure.py)生成模型，[装配测试](../hardware/enclosure/test_fit.py)检查包络，[评审脚本](../hardware/enclosure/review.py)生成[整机视图](images/openride-v3.png)及[灯光状态](images/light-states.png)。重建命令见[本地复现](PROTOTYPE.md#本地复现)。

## 无线分工

2026-12-01 定（O3）。三方各管一段，配对名单只存主控一处：

```
            手机 App
              │ BLE：OpenRide 服务（PROTOCOL.md）。主控是手机唯一能看到的码表设备
              ▼
   ┌────────────────────────┐   UART 1 Mbaud，RTS/CTS，hub.proto     ┌────────────────────────┐
   │ 主控                   │ ── 密钥、配对名单、扫描、电源模式 ──►   │ 传感器中心 nRF54L10     │ ◄── ANT+ 传感器
   │  蓝牙：只连手机（默认） │ ◄─ 读数、雷达、连接状态、发现的设备 ── │  ANT 协议栈 + BLE 主机  │ ◄── BLE 传感器
   │  Wi-Fi                 │ ── 电源开关、复位线 ─────────────────► │  只扫描不广播，不存名单 │
   │  配对名单（唯一一份）  │                                        └────────────────────────┘
   └────────────────────────┘
```

| 谁 | 做什么 | 存什么 |
|---|---|---|
| 手机 | 经 BLE 和主控通信；传感器配对经 `SensorCommand` 远程操作（PROTOCOL §13.7） | 不存传感器名单 |
| 主控 | 蓝牙只连手机（默认），Wi-Fi；把配对名单和 ANT+ 网络密钥下发给中心，中心复位后重发；合成传感器快照 | 配对名单（唯一一份） |
| 传感器中心 | 扫描、连接、解析 ANT+ 和蓝牙传感器，读数统一成 `hub.proto` 的消息 | 什么都不存，复位就忘 |

细节：主控侧在 FIRMWARE §8.1，中心固件和串口协议在 SENSOR-HUB.md。

## 推送优先级

偏航后，新路线和转向是小包，先发。底图帧是大包，后发。后台文件（矢量地图包、FIT、升级包）最后。三个队列严格优先，规则见 PROTOCOL §6。

## 底图

下述硬件加速与速度数据来自思澈方案。新平台须重新验证帧缓存、地图工作区和旋转开销。

码表有两条显示路径，上层的路线、箭头、数据格叠加共用：

```
高德（栅格）：手机按当前位置现场出图 → BLE → 码表 PSRAM → ePicasso 平移、旋转
OSM（矢量）：公开的 Mapsforge .map（download.mapsforge.org，按省）→ U 盘拷入，或手机经 Wi-Fi 下载后 BLE 下发 → 码表数据盘 /maps/
             码表按样式文件现场画线、填色、摆文字，画布正北朝上，ePicasso 按车头方向旋转（最快 1.2 s 一次）
```

- 高德出图两条路都保留（2026-11-30 定），按顺序降级：
  1. SDK 画在 App 私有的 VirtualDisplay 上（熄屏不受影响，可离线地图包、车头朝上、自定义样式）。r4-probe 已在模拟器上验证熄屏能出图（ANDROID 第 0 节）。
  2. 虚拟屏被系统关掉或连续出图失败时，改用高德静态地图 API（只要有网即可，正北朝上，码表旋转）。
  3. 都不行时，码表在已有底图上继续平移，叠加路线和箭头（「沿用底图」）。
- 高德不提供原始矢量数据，只能走栅格，高德的图不存到码表上。
- OSM 走矢量（2026-11-30 定）：存储小（省级 35~177 MB）、任意缩放清晰、车头朝上旋转时文字重新摆正、样式可由用户修改。代价是固件要带一个小型地图渲染引擎，难点在文字摆放和避让。文件用公开的 Mapsforge `.map`（2026-12-01，D2），解码按公开规范自己写，不维护转换器。
- 旋转：SF32LB52 的 ePicasso 支持 0.1° 步长的任意角度旋转（FIRMWARE 第 5 节），转弯不用等手机重画。任意角旋转慢（约 0.55 百万像素/秒），所以转好的结果存起来，最快 1.2 s 转一次，之间只平移（MAPFORMAT 7.6）。栅格图正北朝上时文字会跟着斜，这是静态图降级已接受的代价。
- 地图文件是 Mapsforge 的公开格式（固件读 3~5 版）；样式文件是本项目的公开契约，带版本号（MAPFORMAT 第 5、9 节）。

## 存储与 U 盘导出

- S31 方案使用独立启动 NOR，焊接 SD NAND 用于数据盘。新平台分区布局待固件移植时验证。数据盘上的目录只在 FIRMWARE §9.1 定义。
- 插上电脑：码表写完并关闭当前 FIT，卸载数据盘，再把数据盘交给电脑。拔线或弹出后重新挂载。电脑和码表不同时写同一个文件系统。
- 只在电脑枚举 USB 时进 U 盘模式，接充电宝时继续记录。骑行中插电脑本次骑行是结束还是继续，见 ui.md Q11。
- 只用 FAT32（FIRMWARE §10.1）。
- 数据盘根目录有固件生成的 `AGENTS.md`，任何 agent 读它就能分析骑行数据。

## 开发方式

- [模拟器](DEVELOPMENT.md#32-模拟器截图回放)使用 480×800 画面检查页面和骑行回放。旧分辨率用于回归。
- [主板与外壳检查](PROTOTYPE.md)先核对连接和尺寸，再按[实物验收](DEVKIT-TEST.md)测试定位、屏幕、光边和续航。
- 思澈设备的接线、固件平台和实测结果仅适用于[旧开发板](https://github.com/PathGao/openride/blob/38c76fa/docs/DEVKIT-TEST.md)。

## 仓库布局

单仓库。协议是固件和 App 共同遵守的契约，改协议必须在同一个提交里同时改 `.proto`、PROTOCOL.md 和两端代码。

```
proto/       协议定义（唯一来源，各端从这里生成代码）：openride/link 手机 ↔ 码表 BLE，openride/hub 主控 ↔ 传感器中心 UART
firmware/    码表固件（SiFli SDK + RT-Thread），含 PC 模拟器 sim/，目录见 FIRMWARE 第 2 节
Tools/       电脑端小工具（无屏运行的画面查看程序等）
android/     安卓 App，目录见 ANDROID 第 2 节
ios/         iOS App（后做）
hardware/    mainboard/ 新主板，sourcing/ 选型和预算，enclosure/enclosure.py 外壳。旧版资料见文档地图。
server/      社区服务器（后做）
experiments/ 一次性验证（r4-probe：手机熄屏出图）
docs/
```

各部分独立打 tag 发版：`fw-v*`、`android-v*`、`hw-v*`。

## 工具链

都装在主 checkout 的 `D:\Code_Projects\openride\.toolchain\`（已在 `.gitignore`），worktree 里没有，用绝对路径引用。新机器用 `Tools/setup.sh` 装（DEVELOPMENT.md 第 2 节）：

| 工具 | 位置 | 说明 |
|---|---|---|
| SiFli SDK v2.5.2 + 编译器 | `.toolchain\sifli\` | 激活脚本 `env.ps1`（只支持 PowerShell），见 FIRMWARE 1.1 节 |
| Android SDK、JDK 17、Gradle 8.11.1 | `.toolchain\android-sdk`、`jdk-17.0.21.1+2`、`gradle-8.11.1` | 见 ANDROID 第 17 节 |
| PC 端 C 工具链（`firmware/core` 单测） | `.toolchain\host\` | LLVM-MinGW、nanopb 生成器、fitdecode 虚拟环境；CMake 和 Ninja 复用 `sifli\tools`。来源和装法见 FIRMWARE 第 16 节 |
| KiCad 9.0.9 | `.toolchain\kicad` | 从安装包解压，没有注册表项和开始菜单，`kicad\bin\kicad.exe` 直接运行。`env.sh` 已把 `kicad-cli` 加进 PATH。所有人都用 9.x，不用 10（9 打不开 10 保存的工程） |
| CadQuery | [外壳依赖](../hardware/enclosure/pyproject.toml)及 uv.lock | [重建脚本](../hardware/enclosure/build.sh) |

## 可定制的层次

1. 地图样式：高德模式在手机端用高德自定义样式；OSM 矢量模式用码表数据盘上的样式文件（MAPFORMAT 第 5 节）。
2. 数据页布局：数据盘上的 `/config/layout.json`，App 或电脑上改，不用重新编译固件。
3. 手机端插件：按公开协议发「自定义数据格」和「提醒」消息，码表只负责显示（PROTOCOL §13.10，ANDROID 第 11 节）。官方插件「AI 教练」走同一条路；码表端实时的「骑行模型」是码表端插件（ANDROID 第 12 节）。
4. 码表端插件：WASM 格式，不用重刷固件就能装；宿主开放全部固件接口（骑行数据、数据格、提醒、光边、无线、存储、电源），不做权限限制。光边动画只过两条全局安全规则（design/light.md 第 9 节）。插件算出的数据写入 FIT 开发者字段（FIRMWARE 第 15 节，后做）。
5. 固件：开源，可自行编译、刷写。

插件接口和 BLE 协议一样是公开契约，带版本号，改动要保持向后兼容。

## 文档地图

每个问题只在一处回答，其他文档引用它。

| 文档 | 管什么 | 唯一定义的东西 |
|---|---|---|
| [ROADMAP.md](ROADMAP.md) | 做什么、不做什么、顺序 | Doing / Planned / Done / Not Do |
| [DESIGN.md](DESIGN.md) | 和用户定下来的产品决策、术语、视觉 | 术语表 |
| ARCHITECTURE.md（本文） | 总体分工、数据流、仓库布局、工具链 | 仓库布局、工具链位置 |
| [DEVELOPMENT.md](DEVELOPMENT.md) | 搭环境、构建、测试、密钥与 Key 的申请和存放、分支与 PR、CI | 安装脚本 `Tools/setup.sh` 的用法、CI 任务表 |
| [design/ui.md](design/ui.md) + [mockups/](design/mockups/) | 码表界面：页面、状态、按键、提醒、颜色、字体（提案，用户确认后搬进 DESIGN.md） | 界面状态和转换、按键映射、用户可见文案 |
| [design/light.md](design/light.md) + [light-animations.json](design/light-animations.json) | 光边：硬件编号、颜色、优先级与裁决、动画清单、全局安全规则、柔光实现（提案） | 动画定义（json，固件、插件、网站、预览页共用） |
| [PROTOCOL.md](PROTOCOL.md) + `proto/` | 手机 ↔ 码表 BLE 协议：GATT、分片、队列、传输、会话、各消息细则；配件联动事件 | 消息定义（`.proto`）、链路行为 |
| [MAPFORMAT.md](MAPFORMAT.md) | OSM 离线地图（Mapsforge `.map`）的解码、样式文件、码表渲染、数据来源与署名 | 地图文件格式、地图引擎状态 |
| [FIRMWARE.md](FIRMWARE.md) | 码表固件：线程、硬件抽象、显示管线、融合、存储、OTA、模拟器 | 数据盘目录（§9.1）、SD NAND 分区表（§10.1）、存储状态机 |
| [SENSOR-HUB.md](SENSOR-HUB.md) + `proto/openride/hub/` | nRF54L 传感器中心：分工、主控 ↔ 中心串口协议、中心固件、模组选型、烧录 | 中心协议（`hub.proto`） |
| [ANDROID.md](ANDROID.md) | 安卓 App：模块、BLE、高德与 OSM、出图、离线地图下载、插件、教练、录数据 | — |
| [RECORDING.md](RECORDING.md) | 手机录的骑行数据文件，App 写、固件模拟器读 | 回放文件格式 |
| [主板](../hardware/mainboard/) | 电路、机械定位及待核接口 | [连接表](../hardware/mainboard/connections.csv)和[机械坐标](../hardware/mainboard/mechanical.json) |
| [PROTOTYPE.md](PROTOTYPE.md) | 设计检查 | 本地复现命令 |
| [DEVKIT-TEST.md](DEVKIT-TEST.md) | 实物验收 | 新平台测试顺序及预期 |
| [JLCPCB.md](JLCPCB.md) | 嘉立创打样 | 投产前检查 |
| [BOM.md](BOM.md) | 选型和估算 | 候选物料、价格与功耗 |
| [历史调研](https://github.com/PathGao/openride/tree/38c76fa/docs/research) | 旧代码注释中的 research/ 路径均指这一快照 | 只作出处 |

链路行为以 PROTOCOL 为准，产品决策以 DESIGN 为准，数据盘目录以 FIRMWARE §9.1 为准。
