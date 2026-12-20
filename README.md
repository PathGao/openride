# OpenRide

一款用顶部光带提示转向的自行车码表。手机负责规划路线，码表用卫星定位跟随路线，显示地图、骑行数据和下一处转弯。转向时，对应一侧的灯从斜角一直亮到侧边。

[体验站](https://pathgao.github.io/openride-site/) · [主板移交](hardware/mainboard/README.md) · [物料与功耗](docs/BOM.md) · [开发指南](docs/DEVELOPMENT.md) · [路线图](docs/ROADMAP.md)

![OpenRide 设计预览，正面显示右转提示，斜面有橙色主键，背面有卡座与 USB-C 盖](docs/images/openride-v3.png)

**ESP-S31 正在做硬件设计。** 上图是外壳模型与模拟器画面的合成预览。主板还没有完成封装和布线，整机没有打样。仓库中的 EDA 和物料文件供设计评审，不能直接下单。

## 骑行时看什么

<p>
  <img width="23%" alt="右转与骑行数据" src="firmware/sim/screenshots/480x800/39-data-4-turn.png">
  <img width="23%" alt="日间矢量地图" src="firmware/sim/screenshots/480x800/24-map-osm-day.png">
  <img width="23%" alt="爬坡页" src="firmware/sim/screenshots/480x800/10-climb.png">
  <img width="23%" alt="夜间转向与骑行数据" src="firmware/sim/screenshots/480x800/40-data-4-turn-night.png">
</p>

以上为 480 × 800 模拟器截图。手机端通过蓝牙低功耗协议发送路线和导航信息。码表端的地图渲染、航位推算、骑行记录和光带动画可以在电脑上测试。安卓调试版内置演示码表，开发时无需连接样机。

## 硬件设计

| 部分 | 当前方案 | 还要验证 |
|---|---|---|
| 主板 | ESP32-S31 裸芯片，四层板预布局 | 供电、射频、封装、布线及单双面贴装成本 |
| 显示 | 3.5 英寸、480 × 800、并行 RGB，目标全贴合 | 排线、触控、阳光下可读性和背光功耗 |
| 光带与定位 | 一体烟灰罩、12 颗独立 RGB、18 × 18 mm 双频天线候选 | 导光均匀度、天线接收和灯光干扰 |
| 外壳 | 四枚侧键、底部斜面主键、背面 USB-C | 采光窗与遮光、扬声器安装与音腔、出声孔、密封 |
| 续航 | 3520 mAh 候选电池，导航目标约 20 小时 | 日光高亮场景和实机续航 |
| 成本 | 目标低于 400 元，100 台混合估算约 490 元/台 | 补齐缺价物料，另计装配费 |

![十二灯从左侧经两处斜角延伸到右侧，中央留给天线和心情件](docs/images/led-coverage.png)

灯位按左侧、左斜角、顶部、右斜角、右侧分成 2、2、4、2、2 颗。图中箭头表示设计出光方向。点灯自检固件已编译，尚未在板上验证。

## 从哪里开始

| 要做的事 | 入口 |
|---|---|
| 接手 ESP-S31 主板 | [设计依据与检查结果](hardware/mainboard/README.md) · [嘉立创 EDA 专业版转换工程](hardware/mainboard/easyeda/) · [逐位号 BOM](hardware/sourcing/board-bom.csv) |
| 检查结构与装配 | [机械坐标](hardware/mainboard/mechanical.json) · [外壳模型](hardware/enclosure/) · [原型验证](docs/PROTOTYPE.md) |
| 运行模拟器或安卓 App | [开发环境与命令](docs/DEVELOPMENT.md) · [安卓](docs/ANDROID.md) · [固件](docs/FIRMWARE.md) |
| 理解系统 | [架构](docs/ARCHITECTURE.md) · [产品设计](docs/DESIGN.md) · [蓝牙协议](docs/PROTOCOL.md) · [地图格式](docs/MAPFORMAT.md) |
| 验证板级功能 | [S31 自检固件](firmware/port/s31/) · [实物验收](docs/DEVKIT-TEST.md) · [打样前检查](docs/JLCPCB.md) |

默认分支 [ESP-S31](https://github.com/PathGao/openride/tree/ESP-S31) 用于新板开发。[SF32LB57](https://github.com/PathGao/openride/tree/SF32LB57) 保留思澈平台的固件、旧板和工装。提交改动前请核对目标平台，参阅[贡献指南](.github/CONTRIBUTING.md)。

## 许可

固件、App、电路板和外壳设计采用 [PolyForm Noncommercial 1.0.0](LICENSE.md)。商业使用请联系 PathGao。
